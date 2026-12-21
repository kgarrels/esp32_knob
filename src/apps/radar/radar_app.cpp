#include "apps/radar/radar_app.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>

#include <cmath>

#include "apps/radar/adsb_client.h"
#include "core/ui.h"
#include "hal/haptics.h"

// Everything is drawn by one object's draw handler. To keep the frame rate up
// only what changed is invalidated: a blip's box (with its trace) when it
// moves.
namespace apps::radar {
namespace {

constexpr int kSize = 360;
constexpr int kC = kSize / 2;      // centre
constexpr int kR = 166;            // outer ring radius in px
// Zoom steps of the knob, in km.
constexpr int kRangesKm[] = {1, 2, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
constexpr int kRangeCount = sizeof(kRangesKm) / sizeof(kRangesKm[0]);
static_assert(kRangesKm[kRangeCount - 1] <= adsb::kMaxRangeKm, "adsb client fetches less than the largest zoom");
constexpr uint32_t kMoveEveryMs = 1000;  // dead-reckoning update
constexpr uint32_t kMaxDeadReckonMs = 90000;
constexpr int kLabelW = 78, kLabelH = 34;
// Trace: the positions adsb.lol reported over the last kTraceMs (one per
// fetch, so a point every 30 s), drawn behind the aircraft. Recorded only
// while the radar is shown, since that is when it fetches.
constexpr int kTracePts = 8;
constexpr uint32_t kTraceMs = 180000;
constexpr lv_opa_t kTraceOpa = 170;  // dim, so the aircraft stand out
constexpr uint32_t kTrackForgetMs = 60000;  // drop an aircraft not seen this long
constexpr int kMaxTracks = adsb::kMaxPlanes + 40;
constexpr float kDeg = M_PI / 180.0f;
constexpr int kTapRadiusPx = 26;    // how close a tap must land to an aircraft
constexpr int kTapMaxMovePx = 15;   // more finger travel is a swipe, not a tap

const lv_color_t kGreen = lv_color_hex(0x50FF8C);
const lv_color_t kRed = lv_color_hex(0xFF5A5A);

// Altitude colours as on ADS-B Exchange / tar1090: the hue runs from orange
// on the ground through yellow and green to blue and magenta up high, at 88 %
// saturation with a per-hue lightness. Interpolated linearly between points.
struct Stop { float x, y; };
constexpr Stop kHueByAlt[] = {
    {0, 20}, {2000, 32.5f}, {4000, 43}, {6000, 54}, {8000, 72},
    {9000, 85}, {11000, 140}, {40000, 300}, {51000, 360},
};
constexpr Stop kLightByHue[] = {
    {0, 53}, {20, 50}, {32, 54}, {40, 52}, {46, 51}, {50, 46}, {60, 43}, {80, 41},
    {100, 41}, {120, 41}, {140, 41}, {160, 40}, {180, 40}, {190, 44}, {198, 50},
    {200, 58}, {220, 58}, {240, 58}, {255, 55}, {266, 55}, {270, 58}, {280, 58},
    {290, 47}, {300, 43}, {310, 48}, {320, 48}, {340, 52}, {360, 53},
};

template <size_t N>
float interp(const Stop (&t)[N], float x) {
  if (x <= t[0].x) return t[0].y;
  for (size_t i = 1; i < N; ++i)
    if (x < t[i].x) return t[i - 1].y + (t[i].y - t[i - 1].y) * (x - t[i - 1].x) / (t[i].x - t[i - 1].x);
  return t[N - 1].y;
}

lv_color_t hsl(float h, float s, float l) {
  s /= 100; l /= 100;
  const float c = (1 - fabsf(2 * l - 1)) * s;
  const float hp = fmodf(h, 360.0f) / 60.0f;
  const float x = c * (1 - fabsf(fmodf(hp, 2.0f) - 1));
  float r = 0, g = 0, b = 0;
  if (hp < 1) { r = c; g = x; } else if (hp < 2) { r = x; g = c; } else if (hp < 3) { g = c; b = x; }
  else if (hp < 4) { g = x; b = c; } else if (hp < 5) { r = x; b = c; } else { r = c; b = x; }
  const float m = l - c / 2;
  return lv_color_make(static_cast<uint8_t>(lroundf((r + m) * 255)), static_cast<uint8_t>(lroundf((g + m) * 255)),
                       static_cast<uint8_t>(lroundf((b + m) * 255)));
}

lv_color_t altitudeColor(const adsb::Plane &p) {
  if (p.emergency) return kRed;
  if (p.ground) return lv_color_hex(0x9E9E9E);   // grey on the ground
  if (!p.hasAlt) return lv_color_hex(0x7F7F7F);  // unknown altitude
  const float h = interp(kHueByAlt, static_cast<float>(p.alt));
  return hsl(h, 88, interp(kLightByHue, h));
}

struct TracePt {
  float xKm, yKm;  // relative to the centre, east / north
  uint32_t ms;
  lv_color_t color;  // altitude colour at that point
};

struct Track {
  char hex[8];
  uint32_t lastSeenMs;
  uint8_t n;
  TracePt pts[kTracePts];  // oldest first
};

struct Blip {
  bool shown = false;
  int16_t track = -1;         // index into tracks
  lv_point_t trace[kTracePts];  // trace points in px, relative to the radar
  uint8_t traceN = 0;
  lv_coord_t x = 0, y = 0;    // position relative to the radar object
  lv_coord_t ex = 0, ey = 0;  // end of the 1-minute vector
  bool hasVec = false;
  lv_area_t box{};            // what we last invalidated for it
  char line2[16] = "";        // flight level + climb sign, speed
  lv_color_t color{};         // by altitude
};

lv_obj_t *radar = nullptr;
lv_obj_t *infoLabel = nullptr;
lv_obj_t *errLabel = nullptr;
lv_obj_t *card = nullptr;  // details of the tapped aircraft
lv_obj_t *cardTitle = nullptr;
lv_obj_t *cardBody = nullptr;
char selHex[8] = "";       // tapped aircraft, "" if none
lv_point_t pressAt{};

adsb::Snapshot snap;
Blip blips[adsb::kMaxPlanes];
Track *tracks = nullptr;  // kMaxTracks, in PSRAM
int trackCount = 0;
int rangeKm = 50;
uint32_t lastMoveMs = 0, rangeChangedMs = 0;
bool rangeDirty = false;
Preferences prefs;

// --- geometry ---------------------------------------------------------------

// Index of the zoom step closest to `km`.
int rangeIndex(int km) {
  int best = 0;
  for (int i = 1; i < kRangeCount; ++i)
    if (abs(kRangesKm[i] - km) < abs(kRangesKm[best] - km)) best = i;
  return best;
}

float pxPerKm() { return static_cast<float>(kR) / rangeKm; }

void polar(float deg, float r, lv_coord_t &x, lv_coord_t &y) {
  x = static_cast<lv_coord_t>(lroundf(kC + sinf(deg * kDeg) * r));
  y = static_cast<lv_coord_t>(lroundf(kC - cosf(deg * kDeg) * r));
}

void grow(lv_area_t &a, lv_coord_t x, lv_coord_t y) {
  a.x1 = LV_MIN(a.x1, x); a.y1 = LV_MIN(a.y1, y);
  a.x2 = LV_MAX(a.x2, x); a.y2 = LV_MAX(a.y2, y);
}

// Invalidate an area given relative to the radar object.
void invalidate(const lv_area_t &rel) {
  lv_area_t a = rel;
  lv_area_t c;
  lv_obj_get_coords(radar, &c);
  lv_area_move(&a, c.x1, c.y1);
  lv_obj_invalidate_area(radar, &a);
}

// --- traces -----------------------------------------------------------------

void projectKm(double lat, double lon, float &xKm, float &yKm) {
  xKm = (lon - adsb::kCenterLon) * 111.32f * cosf(adsb::kCenterLat * kDeg);
  yKm = (lat - adsb::kCenterLat) * 110.574f;
}

// Adds the positions of a new snapshot to the traces and links each blip to
// its track.
void updateTracks(lv_color_t (*colorOf)(const adsb::Plane &)) {
  const uint32_t now = millis();
  // Forget old points and aircraft that went away.
  int w = 0;
  for (int t = 0; t < trackCount; ++t) {
    Track &tr = tracks[t];
    if (now - tr.lastSeenMs > kTrackForgetMs) continue;
    int keep = 0;
    for (int j = 0; j < tr.n; ++j)
      if (now - tr.pts[j].ms <= kTraceMs) tr.pts[keep++] = tr.pts[j];
    tr.n = keep;
    if (w != t) tracks[w] = tr;
    ++w;
  }
  trackCount = w;

  for (int i = 0; i < snap.count; ++i) {
    const adsb::Plane &p = snap.planes[i];
    int t = 0;
    while (t < trackCount && strcmp(tracks[t].hex, p.hex) != 0) ++t;
    if (t == trackCount) {
      if (trackCount == kMaxTracks) {  // full: reuse the longest unseen one
        t = 0;
        for (int u = 1; u < trackCount; ++u)
          if (tracks[u].lastSeenMs < tracks[t].lastSeenMs) t = u;
      } else {
        ++trackCount;
      }
      strlcpy(tracks[t].hex, p.hex, sizeof(tracks[t].hex));
      tracks[t].n = 0;
    }
    Track &tr = tracks[t];
    tr.lastSeenMs = now;
    blips[i].track = static_cast<int16_t>(t);

    TracePt pt;
    projectKm(p.lat, p.lon, pt.xKm, pt.yKm);
    pt.ms = p.posMs;
    pt.color = colorOf(p);
    if (tr.n && tr.pts[tr.n - 1].ms == pt.ms) continue;  // no new position
    if (tr.n == kTracePts) {
      memmove(tr.pts, tr.pts + 1, sizeof(TracePt) * (kTracePts - 1));
      --tr.n;
    }
    tr.pts[tr.n++] = pt;
  }
}

// --- blips ------------------------------------------------------------------

void placeBlips(bool all) {
  const uint32_t now = millis();
  const float k = pxPerKm();
  for (int i = 0; i < snap.count; ++i) {
    const adsb::Plane &p = snap.planes[i];
    Blip &b = blips[i];
    // Position now: last report plus dead reckoning along the track.
    float xKm, yKm;
    projectKm(p.lat, p.lon, xKm, yKm);
    const bool moving = !std::isnan(p.track) && !std::isnan(p.gs) && !p.ground;
    if (moving) {
      const uint32_t age = LV_MIN(now - p.posMs, kMaxDeadReckonMs);
      const float km = p.gs * 1.852f * age / 3600000.0f;
      xKm += sinf(p.track * kDeg) * km;
      yKm += cosf(p.track * kDeg) * km;
    }
    const bool shown = hypotf(xKm, yKm) <= rangeKm;

    Blip nb = b;
    nb.shown = shown;
    if (shown) {
      nb.x = static_cast<lv_coord_t>(lroundf(kC + xKm * k));
      nb.y = static_cast<lv_coord_t>(lroundf(kC - yKm * k));
      nb.hasVec = moving;
      if (moving) {
        const float vpx = p.gs * 1.852f / 60.0f * k;  // one minute
        nb.ex = static_cast<lv_coord_t>(lroundf(nb.x + sinf(p.track * kDeg) * vpx));
        nb.ey = static_cast<lv_coord_t>(lroundf(nb.y - cosf(p.track * kDeg) * vpx));
      }
      nb.box = {static_cast<lv_coord_t>(nb.x - 9), static_cast<lv_coord_t>(nb.y - kLabelH / 2),
                static_cast<lv_coord_t>(nb.x + 8 + kLabelW), static_cast<lv_coord_t>(nb.y + kLabelH / 2)};
      if (moving) grow(nb.box, nb.ex, nb.ey);
      // The trace only changes with a new snapshot or range (all == true).
      if (all) {
        nb.traceN = 0;
        if (nb.track >= 0) {
          const Track &tr = tracks[nb.track];
          for (int j = 0; j < tr.n; ++j) {
            const float tx = LV_CLAMP(-2000.0f, kC + tr.pts[j].xKm * k, 2000.0f);
            const float ty = LV_CLAMP(-2000.0f, kC - tr.pts[j].yKm * k, 2000.0f);
            nb.trace[nb.traceN++] = {static_cast<lv_coord_t>(lroundf(tx)), static_cast<lv_coord_t>(lroundf(ty))};
          }
        }
      }
      for (int j = 0; j < nb.traceN; ++j) grow(nb.box, nb.trace[j].x, nb.trace[j].y);
      nb.box.x1 = LV_MAX(nb.box.x1, 0);
      nb.box.y1 = LV_MAX(nb.box.y1, 0);
      nb.box.x2 = LV_MIN(nb.box.x2, kSize - 1);
      nb.box.y2 = LV_MIN(nb.box.y2, kSize - 1);
      nb.box.x1 -= 2; nb.box.y1 -= 2; nb.box.x2 += 2; nb.box.y2 += 2;
    }
    const bool changed = all || nb.shown != b.shown ||
                         (shown && (nb.x != b.x || nb.y != b.y || nb.ex != b.ex || nb.ey != b.ey));
    if (changed) {
      if (b.shown) invalidate(b.box);
      if (nb.shown) invalidate(nb.box);
    }
    b = nb;
  }
}

void rebuild() {
  // Old blips go away entirely.
  for (Blip &b : blips) {
    if (b.shown) invalidate(b.box);
    b.shown = false;
    b.track = -1;
  }
  if (tracks) updateTracks(altitudeColor);
  for (int i = 0; i < snap.count; ++i) {
    const adsb::Plane &p = snap.planes[i];
    Blip &b = blips[i];
    b.color = altitudeColor(p);
    char fl[8];
    if (p.ground) strlcpy(fl, "GND", sizeof(fl));
    else if (p.hasAlt) snprintf(fl, sizeof(fl), "%03ld", static_cast<long>(lroundf(p.alt / 100.0f)));
    else strlcpy(fl, "---", sizeof(fl));
    const char *vs = p.vs > 300 ? "+" : p.vs < -300 ? "-" : " ";
    if (std::isnan(p.gs)) snprintf(b.line2, sizeof(b.line2), "%s%s", fl, vs);
    else snprintf(b.line2, sizeof(b.line2), "%s%s %ld", fl, vs, static_cast<long>(lroundf(p.gs)));
  }
  placeBlips(true);
}

// --- drawing ----------------------------------------------------------------

void drawLine(lv_draw_ctx_t *dc, lv_coord_t ox, lv_coord_t oy, lv_coord_t x1, lv_coord_t y1, lv_coord_t x2,
              lv_coord_t y2, lv_color_t col, lv_opa_t opa, lv_coord_t w) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = col;
  d.opa = opa;
  d.width = w;
  const lv_point_t a = {static_cast<lv_coord_t>(ox + x1), static_cast<lv_coord_t>(oy + y1)};
  const lv_point_t b = {static_cast<lv_coord_t>(ox + x2), static_cast<lv_coord_t>(oy + y2)};
  lv_draw_line(dc, &d, &a, &b);
}

void drawText(lv_draw_ctx_t *dc, lv_coord_t x, lv_coord_t y, const char *text, lv_color_t col, lv_opa_t opa,
              const lv_font_t *font = &lv_font_montserrat_14, lv_text_align_t align = LV_TEXT_ALIGN_LEFT,
              lv_coord_t w = kLabelW) {
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.color = col;
  d.opa = opa;
  d.font = font;
  d.align = align;
  lv_area_t a = {x, y, static_cast<lv_coord_t>(x + w), static_cast<lv_coord_t>(y + 2 * font->line_height)};
  lv_draw_label(dc, &d, &a, text, nullptr);
}

void onDraw(lv_event_t *e) {
  lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
  lv_area_t c;
  lv_obj_get_coords(radar, &c);
  const lv_coord_t ox = c.x1, oy = c.y1;
  const lv_point_t center = {static_cast<lv_coord_t>(ox + kC), static_cast<lv_coord_t>(oy + kC)};

  // Range rings: five, whatever the range, labelled towards the north-east.
  lv_draw_arc_dsc_t ad;
  lv_draw_arc_dsc_init(&ad);
  ad.color = kGreen;
  ad.width = 1;
  for (int i = 1; i <= 5; ++i) {
    const int r = kR * i / 5;
    ad.opa = i == 5 ? 140 : 50;
    lv_draw_arc(dc, &ad, &center, r, 0, 360);
    char km[8];
    const int tenths = rangeKm * i * 2;  // rangeKm * i / 5 in 0.1 km
    if (tenths % 10) snprintf(km, sizeof(km), "%d.%d", tenths / 10, tenths % 10);
    else snprintf(km, sizeof(km), "%d", tenths / 10);
    const lv_coord_t lx = static_cast<lv_coord_t>(ox + kC + r * 0.707f + 2);
    const lv_coord_t ly = static_cast<lv_coord_t>(oy + kC - r * 0.707f - 16);
    if (i < 5) drawText(dc, lx, ly, km, kGreen, 120, &lv_font_montserrat_14, LV_TEXT_ALIGN_LEFT, 40);
  }
  // Cross hair and 30° ticks.
  drawLine(dc, ox, oy, kC - kR, kC, kC + kR, kC, kGreen, 35, 1);
  drawLine(dc, ox, oy, kC, kC - kR, kC, kC + kR, kGreen, 35, 1);
  for (int deg = 0; deg < 360; deg += 30) {
    lv_coord_t x1, y1, x2, y2;
    polar(deg, kR, x1, y1);
    polar(deg, kR - 8, x2, y2);
    drawLine(dc, ox, oy, x1, y1, x2, y2, kGreen, 140, 1);
  }
  static const char *const kCompass[] = {"N", "E", "S", "W"};
  for (int i = 0; i < 4; ++i) {
    lv_coord_t x, y;
    polar(i * 90.0f, kR - 20, x, y);
    drawText(dc, ox + x - 10, oy + y - 8, kCompass[i], kGreen, 200, &lv_font_montserrat_14,
             LV_TEXT_ALIGN_CENTER, 20);
  }

  // Centre: the airfield.
  lv_draw_rect_dsc_t rd;
  lv_draw_rect_dsc_init(&rd);
  rd.bg_color = lv_color_white();
  rd.radius = LV_RADIUS_CIRCLE;
  lv_area_t dot = {static_cast<lv_coord_t>(center.x - 3), static_cast<lv_coord_t>(center.y - 3),
                   static_cast<lv_coord_t>(center.x + 3), static_cast<lv_coord_t>(center.y + 3)};
  lv_draw_rect(dc, &rd, &dot);
  drawText(dc, center.x + 6, center.y + 2, adsb::kCenterName, kGreen, 170);

  // Aircraft.
  rd.radius = 0;
  for (int i = 0; i < snap.count; ++i) {
    const Blip &b = blips[i];
    if (!b.shown) continue;
    const lv_color_t col = b.color;
    if (selHex[0] && !strcmp(snap.planes[i].hex, selHex)) {  // selection frame
      lv_draw_rect_dsc_t fd;
      lv_draw_rect_dsc_init(&fd);
      fd.bg_opa = LV_OPA_TRANSP;
      fd.border_color = col;
      fd.border_width = 2;
      lv_area_t fr = {static_cast<lv_coord_t>(ox + b.x - 8), static_cast<lv_coord_t>(oy + b.y - 8),
                      static_cast<lv_coord_t>(ox + b.x + 8), static_cast<lv_coord_t>(oy + b.y + 8)};
      lv_draw_rect(dc, &fd, &fr);
    }
    // Trace: each segment in the altitude colour of its newer end, the last
    // one up to where the aircraft is now.
    if (b.traceN) {
      const Track &tr = tracks[b.track];
      for (int j = 0; j < b.traceN; ++j) {
        const lv_point_t &a = b.trace[j];
        const bool last = j + 1 == b.traceN;
        const lv_coord_t x2 = last ? b.x : b.trace[j + 1].x, y2 = last ? b.y : b.trace[j + 1].y;
        drawLine(dc, ox, oy, a.x, a.y, x2, y2, last ? col : tr.pts[j + 1].color, kTraceOpa, 2);
      }
    }
    if (b.hasVec) drawLine(dc, ox, oy, b.x, b.y, b.ex, b.ey, col, LV_OPA_COVER, 1);
    rd.bg_color = col;
    lv_area_t sq = {static_cast<lv_coord_t>(ox + b.x - 3), static_cast<lv_coord_t>(oy + b.y - 3),
                    static_cast<lv_coord_t>(ox + b.x + 3), static_cast<lv_coord_t>(oy + b.y + 3)};
    lv_draw_rect(dc, &rd, &sq);
    char text[32];
    snprintf(text, sizeof(text), "%s\n%s", snap.planes[i].callsign, b.line2);
    drawText(dc, ox + b.x + 8, oy + b.y - 16, text, col, LV_OPA_COVER);
  }
}

// --- details card -----------------------------------------------------------

int findPlane(const char *hex) {
  for (int i = 0; i < snap.count; ++i)
    if (!strcmp(snap.planes[i].hex, hex)) return i;
  return -1;
}

void invalidateSelected() {
  const int i = selHex[0] ? findPlane(selHex) : -1;
  if (i >= 0 && blips[i].shown) invalidate(blips[i].box);
}

void closeCard() {
  invalidateSelected();
  selHex[0] = '\0';
  core::ui::setHidden(card, true);
}

void updateCard() {
  if (!selHex[0]) return;
  const int i = findPlane(selHex);
  if (i < 0) {
    core::ui::setText(cardBody, "no longer received");
    return;
  }
  const adsb::Plane &p = snap.planes[i];
  core::ui::setText(cardTitle, p.callsign);
  core::ui::setTextColor(cardTitle, blips[i].color);
  core::ui::setBorderColor(card, blips[i].color);

  char alt[40];
  if (p.ground) strlcpy(alt, "on ground", sizeof(alt));
  else if (!p.hasAlt) strlcpy(alt, "alt unknown", sizeof(alt));
  else if (p.selAlt) snprintf(alt, sizeof(alt), "%ld ft  sel %ld", static_cast<long>(p.alt), static_cast<long>(p.selAlt));
  else snprintf(alt, sizeof(alt), "%ld ft", static_cast<long>(p.alt));
  char spd[40] = "";
  if (!std::isnan(p.gs)) snprintf(spd, sizeof(spd), "%ld kt", static_cast<long>(lroundf(p.gs)));
  if (!std::isnan(p.track))
    snprintf(spd + strlen(spd), sizeof(spd) - strlen(spd), "%strk %ld°", spd[0] ? "   " : "",
             static_cast<long>(lroundf(p.track)) % 360);
  float xKm, yKm;
  projectKm(p.lat, p.lon, xKm, yKm);
  const float brg = fmodf(atan2f(xKm, yKm) / kDeg + 360.0f, 360.0f);
  const unsigned long seen = (millis() - p.posMs) / 1000;

  char body[256];
  snprintf(body, sizeof(body),
           "%s%s%s%s\n"
           "%s\n"
           "V/S %+d fpm\n"
           "%s\n"
           "squawk %s%s\n"
           "%.1f km  %ld° from %s\n"
           "seen %lus ago  •  %s",
           p.reg[0] ? p.reg : "no reg", p.type[0] ? "   " : "", p.type, p.military ? "   MIL" : "",
           alt, p.vs, spd[0] ? spd : "speed unknown", p.squawk[0] ? p.squawk : "-",
           p.emergency ? "  EMERGENCY" : "", hypotf(xKm, yKm), static_cast<long>(lroundf(brg)) % 360,
           adsb::kCenterName, seen, p.hex);
  core::ui::setText(cardBody, body);
}

void onPress(lv_event_t *) {
  lv_indev_get_point(lv_indev_get_act(), &pressAt);
}

void onTap(lv_event_t *) {
  lv_point_t pt;
  lv_indev_get_point(lv_indev_get_act(), &pt);
  if (abs(pt.x - pressAt.x) > kTapMaxMovePx || abs(pt.y - pressAt.y) > kTapMaxMovePx) return;  // a swipe
  lv_area_t c;
  lv_obj_get_coords(radar, &c);
  const int tx = pt.x - c.x1, ty = pt.y - c.y1;

  // Closest aircraft, its square or its label.
  int best = -1, bestD = kTapRadiusPx * kTapRadiusPx + 1;
  for (int i = 0; i < snap.count; ++i) {
    const Blip &b = blips[i];
    if (!b.shown) continue;
    const int dx = tx - b.x, dy = ty - b.y;
    int d = dx * dx + dy * dy;
    if (tx >= b.x + 6 && tx <= b.x + 8 + kLabelW && abs(dy) <= kLabelH / 2) d = LV_MIN(d, 100);
    if (d < bestD) { bestD = d; best = i; }
  }
  if (best < 0) {
    if (selHex[0]) closeCard();
    return;
  }
  invalidateSelected();
  strlcpy(selHex, snap.planes[best].hex, sizeof(selHex));
  invalidateSelected();
  updateCard();
  core::ui::setHidden(card, false);
  haptics::play(haptics::kTick);
}

void onCardTap(lv_event_t *) { closeCard(); }

// --- status -----------------------------------------------------------------

void updateStatus() {
  core::ui::setTextFmt(infoLabel, "%d km   %d aircraft", rangeKm, [] {
    int n = 0;
    for (int i = 0; i < snap.count; ++i) n += blips[i].shown;
    return n;
  }());
  const char *err = "";
  char buf[64];
  switch (snap.state) {
    case adsb::State::NoWlan: err = "no WLAN"; break;
    case adsb::State::Loading: err = "loading..."; break;
    case adsb::State::Error:
      snprintf(buf, sizeof(buf), "%s", snap.detail);
      err = buf;
      break;
    default: break;
  }
  core::ui::setText(errLabel, err);
  core::ui::setHidden(errLabel, !err[0]);
}

// --- app hooks ----------------------------------------------------------------

void create(lv_obj_t *page) {
  prefs.begin("radar", false);
  rangeKm = prefs.getInt("range", 50);
  rangeKm = kRangesKm[rangeIndex(rangeKm)];
  tracks = static_cast<Track *>(heap_caps_calloc(kMaxTracks, sizeof(Track), MALLOC_CAP_SPIRAM));

  radar = lv_obj_create(page);
  lv_obj_remove_style_all(radar);
  lv_obj_set_size(radar, kSize, kSize);
  lv_obj_center(radar);
  lv_obj_clear_flag(radar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(radar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(radar, onDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(radar, onPress, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(radar, onTap, LV_EVENT_CLICKED, nullptr);

  infoLabel = lv_label_create(page);
  lv_obj_set_style_text_font(infoLabel, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(infoLabel, kGreen, 0);
  lv_label_set_text(infoLabel, "");
  lv_obj_align(infoLabel, LV_ALIGN_BOTTOM_MID, 0, -40);

  errLabel = lv_label_create(page);
  lv_obj_set_style_text_font(errLabel, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(errLabel, lv_palette_main(LV_PALETTE_AMBER), 0);
  lv_label_set_text(errLabel, "");
  lv_obj_align(errLabel, LV_ALIGN_TOP_MID, 0, 50);
  lv_obj_add_flag(errLabel, LV_OBJ_FLAG_HIDDEN);

  // Details card, shown when an aircraft is tapped. Tap it to close.
  card = lv_obj_create(page);
  lv_obj_remove_style_all(card);
  lv_obj_set_size(card, 250, LV_SIZE_CONTENT);
  lv_obj_center(card);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x0E1512), 0);
  lv_obj_set_style_bg_opa(card, 240, 0);
  lv_obj_set_style_border_width(card, 2, 0);
  lv_obj_set_style_border_color(card, kGreen, 0);
  lv_obj_set_style_radius(card, 14, 0);
  lv_obj_set_style_pad_all(card, 12, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(card, 4, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(card, onCardTap, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);

  cardTitle = lv_label_create(card);
  lv_obj_set_style_text_font(cardTitle, &lv_font_montserrat_20, 0);
  lv_label_set_text(cardTitle, "");

  cardBody = lv_label_create(card);
  lv_obj_set_style_text_font(cardBody, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(cardBody, lv_color_hex(0xD8E0DC), 0);
  lv_obj_set_style_text_line_space(cardBody, 3, 0);
  lv_label_set_text(cardBody, "");

  adsb::begin();
  updateStatus();
}

void onShow() {
  adsb::setActive(true);
  placeBlips(true);
}

void onHide() {
  adsb::setActive(false);
  closeCard();
}

void tick() {
  const uint32_t now = millis();

  if (adsb::snapshot(snap, snap.seq)) {
    rebuild();
    lastMoveMs = now;
  } else if (rangeDirty) {
    rangeDirty = false;
    lv_obj_invalidate(radar);
    placeBlips(true);
    lastMoveMs = now;
  } else if (now - lastMoveMs >= kMoveEveryMs) {
    lastMoveMs = now;
    placeBlips(false);
  }

  updateStatus();
  updateCard();

  // Store the range once the knob rests.
  if (rangeChangedMs && now - rangeChangedMs > 2000) {
    rangeChangedMs = 0;
    prefs.putInt("range", rangeKm);
  }
}

void onKnob(int32_t slow, int32_t fast) {
  const int idx = LV_CLAMP(0, rangeIndex(rangeKm) + static_cast<int>(slow + fast), kRangeCount - 1);
  const int next = kRangesKm[idx];
  if (next == rangeKm) return;
  rangeKm = next;
  rangeDirty = true;
  rangeChangedMs = millis();
  haptics::play(haptics::kTick);
}

}  // namespace

const core::App app = {
    .name = "radar",
    .create = create,
    .onShow = onShow,
    .onHide = onHide,
    .onKnob = onKnob,
    .tick = tick,
};

}  // namespace apps::radar
