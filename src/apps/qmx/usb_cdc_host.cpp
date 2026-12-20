#include "apps/qmx/usb_cdc_host.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/stream_buffer.h>
#include <freertos/task.h>
#include <string.h>

#include "esp_log.h"
#include "esp_private/usb_phy.h"
#include "usb/usb_helpers.h"
#include "usb/usb_host.h"

namespace apps::qmx::usbcdc {
namespace {

constexpr uint8_t kClassCdcComm = 0x02;
constexpr uint8_t kClassCdcData = 0x0A;
constexpr size_t kRxStreamSize = 1024;
constexpr size_t kOutBufSize = 128;

usb_host_client_handle_t client = nullptr;
StreamBufferHandle_t rxStream = nullptr;
SemaphoreHandle_t txDone = nullptr;
SemaphoreHandle_t txMutex = nullptr;
portMUX_TYPE infoLock = portMUX_INITIALIZER_UNLOCKED;
Info st;

// Open device / port state (client task, plus `open` read by writers).
usb_device_handle_t dev = nullptr;
int dataItf = -1;
int commItf = -1;
uint8_t epIn = 0, epOut = 0;
uint16_t mpsIn = 64;
usb_transfer_t *inXfer = nullptr;
usb_transfer_t *outXfer = nullptr;
usb_transfer_t *ctrlXfer[2] = {};
volatile bool portOpen = false;
volatile bool closing = false;

// Shutdown (end()): the tasks exit when `stopping` is set and signal `exited`.
volatile bool stopping = false;
SemaphoreHandle_t exited = nullptr;
usb_phy_handle_t jtagPhy = nullptr;  // PHY handed back to USB-Serial-JTAG

void setDetail(const char *msg) {
  portENTER_CRITICAL(&infoLock);
  strlcpy(st.detail, msg, sizeof(st.detail));
  portEXIT_CRITICAL(&infoLock);
  Serial.printf("[usbcdc] %s\n", msg);
}

void setOpen(bool open) {
  portOpen = open;
  portENTER_CRITICAL(&infoLock);
  st.open = open;
  portEXIT_CRITICAL(&infoLock);
}

// Watch the USB stack's log for failed enumerations (see clientTask()).
vprintf_like_t prevLog = nullptr;
volatile uint32_t enumFailAt = 0;  // millis() of the last enumeration failure
int captureLog(const char *fmt, va_list args) {
  char line[160];
  va_list copy;
  va_copy(copy, args);
  vsnprintf(line, sizeof(line), fmt, copy);
  va_end(copy);
  if ((strstr(line, "ENUM") || strstr(line, "Enum")) && strstr(line, "fail"))
    enumFailAt = millis() | 1;
  return prevLog ? prevLog(fmt, args) : 0;
}

void inDone(usb_transfer_t *x) {
  if (x->status == USB_TRANSFER_STATUS_COMPLETED && x->actual_num_bytes > 0)
    xStreamBufferSend(rxStream, x->data_buffer, x->actual_num_bytes, 0);
  if (!closing && portOpen && (x->status == USB_TRANSFER_STATUS_COMPLETED ||
                               x->status == USB_TRANSFER_STATUS_TIMED_OUT)) {
    x->num_bytes = mpsIn;
    usb_host_transfer_submit(x);
  }
}

void outDone(usb_transfer_t *x) { xSemaphoreGive(txDone); }

void ctrlDone(usb_transfer_t *) {}

// CDC class requests on the communication interface.
void sendCdcRequest(int slot, uint8_t request, uint16_t value, const uint8_t *data,
                    uint16_t len) {
  if (commItf < 0 || !ctrlXfer[slot]) return;
  usb_transfer_t *x = ctrlXfer[slot];
  auto *setup = reinterpret_cast<usb_setup_packet_t *>(x->data_buffer);
  setup->bmRequestType = 0x21;  // host-to-device, class, interface
  setup->bRequest = request;
  setup->wValue = value;
  setup->wIndex = static_cast<uint16_t>(commItf);
  setup->wLength = len;
  if (len) memcpy(x->data_buffer + sizeof(usb_setup_packet_t), data, len);
  x->num_bytes = sizeof(usb_setup_packet_t) + len;
  x->device_handle = dev;
  x->bEndpointAddress = 0;
  x->callback = ctrlDone;
  x->timeout_ms = 1000;
  usb_host_transfer_submit_control(client, x);
}

void closeDevice() {
  if (!dev) return;
  closing = true;
  setOpen(false);
  if (epIn) usb_host_endpoint_halt(dev, epIn), usb_host_endpoint_flush(dev, epIn);
  if (epOut) usb_host_endpoint_halt(dev, epOut), usb_host_endpoint_flush(dev, epOut);
  vTaskDelay(pdMS_TO_TICKS(20));
  if (dataItf >= 0) usb_host_interface_release(client, dev, dataItf);
  usb_host_device_close(client, dev);
  dev = nullptr;
  dataItf = commItf = -1;
  epIn = epOut = 0;
  xSemaphoreGive(txDone);  // unblock a writer waiting on a dead transfer
  closing = false;
}

void openDevice(uint8_t address) {
  if (dev) return;  // already serving one
  usb_device_handle_t h;
  if (usb_host_device_open(client, address, &h) != ESP_OK) {
    setDetail("device open failed");
    return;
  }
  const usb_device_desc_t *dd = nullptr;
  usb_host_get_device_descriptor(h, &dd);
  portENTER_CRITICAL(&infoLock);
  st.deviceSeen = true;
  if (dd) {
    st.vid = dd->idVendor;
    st.pid = dd->idProduct;
  }
  portEXIT_CRITICAL(&infoLock);

  const usb_config_desc_t *cfg = nullptr;
  if (usb_host_get_active_config_descriptor(h, &cfg) != ESP_OK || !cfg) {
    setDetail("no config descriptor");
    usb_host_device_close(client, h);
    return;
  }

  // Walk all interfaces (alt 0): remember the last CDC comm interface and
  // take the first CDC data interface with a bulk IN + OUT pair.
  int offset = 0;
  const usb_standard_desc_t *d = reinterpret_cast<const usb_standard_desc_t *>(cfg);
  int lastComm = -1;
  bool found = false;
  while ((d = usb_parse_next_descriptor_of_type(d, cfg->wTotalLength, USB_B_DESCRIPTOR_TYPE_INTERFACE,
                                                &offset)) != nullptr) {
    const auto *itf = reinterpret_cast<const usb_intf_desc_t *>(d);
    if (itf->bAlternateSetting != 0) continue;
    if (itf->bInterfaceClass == kClassCdcComm) lastComm = itf->bInterfaceNumber;
    if (itf->bInterfaceClass != kClassCdcData || itf->bNumEndpoints < 2) continue;
    uint8_t in = 0, out = 0;
    uint16_t mps = 64;
    for (int i = 0; i < itf->bNumEndpoints; ++i) {
      int epOff = offset;
      const usb_ep_desc_t *ep =
          usb_parse_endpoint_descriptor_by_index(itf, i, cfg->wTotalLength, &epOff);
      if (!ep || (ep->bmAttributes & 0x03) != 0x02) continue;  // bulk only
      if (ep->bEndpointAddress & 0x80) {
        in = ep->bEndpointAddress;
        mps = ep->wMaxPacketSize & 0x7FF;
      } else {
        out = ep->bEndpointAddress;
      }
    }
    if (in && out) {
      dataItf = itf->bInterfaceNumber;
      commItf = lastComm;
      epIn = in;
      epOut = out;
      mpsIn = mps ? mps : 64;
      found = true;
      break;
    }
  }
  if (!found) {
    setDetail("no CDC serial interface");
    usb_host_device_close(client, h);
    return;
  }
  if (usb_host_interface_claim(client, h, dataItf, 0) != ESP_OK) {
    setDetail("claim of serial interface failed");
    usb_host_device_close(client, h);
    dataItf = commItf = -1;
    return;
  }
  dev = h;
  inXfer->device_handle = outXfer->device_handle = dev;
  inXfer->bEndpointAddress = epIn;
  outXfer->bEndpointAddress = epOut;

  // 115200 8N1, then DTR + RTS (some devices only talk once DTR is set).
  const uint8_t lineCoding[7] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8};
  sendCdcRequest(0, 0x20 /* SET_LINE_CODING */, 0, lineCoding, sizeof(lineCoding));
  sendCdcRequest(1, 0x22 /* SET_CONTROL_LINE_STATE */, 0x0003, nullptr, 0);

  xStreamBufferReset(rxStream);
  setOpen(true);
  inXfer->num_bytes = mpsIn;
  if (usb_host_transfer_submit(inXfer) != ESP_OK) setDetail("bulk IN submit failed");
  char msg[40];
  snprintf(msg, sizeof(msg), "CDC itf %d (comm %d) open", dataItf, commItf);
  setDetail(msg);
}

void clientEvent(const usb_host_client_event_msg_t *msg, void *) {
  switch (msg->event) {
    case USB_HOST_CLIENT_EVENT_NEW_DEV:
      openDevice(msg->new_dev.address);
      break;
    case USB_HOST_CLIENT_EVENT_DEV_GONE:
      if (msg->dev_gone.dev_hdl == dev) {
        closeDevice();
        setDetail("device removed");
      }
      break;
    default:
      break;
  }
}

#if CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
// The Arduino core's IDF build enables the enumeration filter; without a
// callback IDF silently refuses every device. Accept all, configuration 1.
bool enumFilter(const usb_device_desc_t *, uint8_t *bConfigurationValue) {
  *bConfigurationValue = 1;
  return true;
}
#endif

void daemonTask(void *) {
  bool freed = false;
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(pdMS_TO_TICKS(100), &flags);
    if (!stopping) continue;
    // Shutdown: once the client is gone, free the devices and wait until
    // the library reports everything released.
    if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) freed = false;
    if (!client && !freed) {
      usb_host_device_free_all();
      freed = true;
    }
    if (!client && (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE)) break;
    usb_host_lib_info_t li = {};
    if (!client && usb_host_lib_info(&li) == ESP_OK && li.num_devices == 0) break;
  }
  xSemaphoreGive(exited);
  vTaskDelete(nullptr);
}

void clientTask(void *) {
  // Devices that enumerated before the client was registered produce no
  // NEW_DEV event: pick them up here. Retry for a while, the first
  // enumeration may still be running.
  for (int tries = 0; tries < 20 && !dev && !stopping; ++tries) {
    uint8_t addrs[8];
    int n = 0;
    if (usb_host_device_addr_list_fill(sizeof(addrs), addrs, &n) == ESP_OK)
      for (int i = 0; i < n && !dev; ++i) openDevice(addrs[i]);
    if (dev) break;
    usb_host_client_handle_events(client, pdMS_TO_TICKS(250));
  }
  // A failed enumeration (often "check short dev desc" right after plugging
  // in, while the contacts bounce) is not retried by IDF: the device just sits
  // there. Power-cycle the root port to make it enumerate again.
  while (!stopping) {
    usb_host_client_handle_events(client, pdMS_TO_TICKS(250));
    if (stopping) break;
    const uint32_t failed = enumFailAt;
    if (!dev && failed && millis() - failed > 1000) {
      enumFailAt = 0;
      usb_host_lib_set_root_port_power(false);
      vTaskDelay(pdMS_TO_TICKS(200));
      usb_host_lib_set_root_port_power(true);
    }
  }

  // Shutdown: close the port, free the transfers, leave the library.
  xSemaphoreTake(txMutex, portMAX_DELAY);  // no write() in flight
  closeDevice();
  usb_host_transfer_free(inXfer);
  usb_host_transfer_free(outXfer);
  for (auto &x : ctrlXfer) usb_host_transfer_free(x), x = nullptr;
  inXfer = outXfer = nullptr;
  xSemaphoreGive(txMutex);
  usb_host_client_deregister(client);
  client = nullptr;
  xSemaphoreGive(exited);
  vTaskDelete(nullptr);
}

}  // namespace

bool begin() {
  if (client) return true;
  if (!rxStream) {
    rxStream = xStreamBufferCreate(kRxStreamSize, 1);
    txDone = xSemaphoreCreateBinary();
    txMutex = xSemaphoreCreateMutex();
    exited = xSemaphoreCreateCounting(2, 0);
    prevLog = esp_log_set_vprintf(captureLog);
  }
  stopping = false;
  enumFailAt = 0;
  {
    portENTER_CRITICAL(&infoLock);
    st = Info{};
    portEXIT_CRITICAL(&infoLock);
  }
  Serial.println("[usbcdc] USB host on: USB serial log/flashing off");
  Serial.flush();
  delay(20);
  if (jtagPhy) {  // take the PHY back from USB-Serial-JTAG
    usb_del_phy(jtagPhy);
    jtagPhy = nullptr;
  }
  usb_host_config_t hc = {};
  hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
#if CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
  hc.enum_filter_cb = enumFilter;
#endif
  esp_err_t err = usb_host_install(&hc);
  if (err != ESP_OK) {
    setDetail("usb_host_install failed");
    return false;
  }
  xTaskCreatePinnedToCore(daemonTask, "usbh", 4096, nullptr, 5, nullptr, 0);

  usb_host_client_config_t cc = {};
  cc.is_synchronous = false;
  cc.max_num_event_msg = 5;
  cc.async.client_event_callback = clientEvent;
  if (usb_host_client_register(&cc, &client) != ESP_OK) {
    setDetail("client register failed");
    return false;
  }
  usb_host_transfer_alloc(512, 0, &inXfer);
  usb_host_transfer_alloc(kOutBufSize, 0, &outXfer);
  for (auto &x : ctrlXfer) usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + 16, 0, &x);
  inXfer->callback = inDone;
  outXfer->callback = outDone;
  xTaskCreatePinnedToCore(clientTask, "usbcdc", 4096, nullptr, 5, nullptr, 0);
  return true;
}

void end() {
  if (!client) return;
  stopping = true;
  usb_host_client_unblock(client);
  // Client task first (it deregisters), then the daemon (frees devices).
  if (xSemaphoreTake(exited, pdMS_TO_TICKS(2000)) != pdTRUE) setDetail("client stop timeout");
  usb_host_lib_unblock();
  if (xSemaphoreTake(exited, pdMS_TO_TICKS(2000)) != pdTRUE) setDetail("daemon stop timeout");
  if (usb_host_uninstall() != ESP_OK) setDetail("usb_host_uninstall failed");

  // Hand the internal PHY back to USB-Serial-JTAG: serial log and flashing
  // over USB work again.
  usb_phy_config_t pc = {};
  pc.controller = USB_PHY_CTRL_SERIAL_JTAG;
  pc.target = USB_PHY_TARGET_INT;
  if (usb_new_phy(&pc, &jtagPhy) != ESP_OK) jtagPhy = nullptr;
  xStreamBufferReset(rxStream);
  Serial.println("[usbcdc] USB host off: USB serial back");
}

Info info() {
  portENTER_CRITICAL(&infoLock);
  Info i = st;
  portEXIT_CRITICAL(&infoLock);
  return i;
}

size_t read(uint8_t *buf, size_t len) {
  if (!rxStream) return 0;
  return xStreamBufferReceive(rxStream, buf, len, 0);
}

bool write(const uint8_t *buf, size_t len, uint32_t timeoutMs) {
  if (!portOpen || len == 0 || len > kOutBufSize) return false;
  xSemaphoreTake(txMutex, portMAX_DELAY);
  bool ok = false;
  if (!outXfer || !portOpen) {
    xSemaphoreGive(txMutex);
    return false;
  }
  xSemaphoreTake(txDone, 0);  // clear a stale completion
  memcpy(outXfer->data_buffer, buf, len);
  outXfer->num_bytes = len;
  if (portOpen && usb_host_transfer_submit(outXfer) == ESP_OK) {
    ok = xSemaphoreTake(txDone, pdMS_TO_TICKS(timeoutMs)) == pdTRUE &&
         outXfer->status == USB_TRANSFER_STATUS_COMPLETED;
  }
  xSemaphoreGive(txMutex);
  return ok;
}

}  // namespace apps::qmx::usbcdc
