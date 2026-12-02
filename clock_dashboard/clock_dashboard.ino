/*
  Modern Clock Dashboard  -  PREVIEW BUILD (sample data)
  Board : ESP32-2432S028R "CYD" 2.8" 320x240
  Libs  : TFT_eSPI, XPT2046_Touchscreen, ArduinoJson v7 (live mode only)   (WiFi and Preferences are built in)

  DEMO_MODE and WiFi/location settings are in the config.h tab, so you can paste over this
  file with each new version and never retype them.

  Things to tap in the demo:
    - the TIME            : jumps ahead 4 hours (to see the day and night looks)
    - the DATE line       : previews a holiday beside the date (real US holidays show on their own day)
    - the calendar PILL   : cycles appointment / birthday / news headline
    - the WEATHER card    : cycles the six weather icons (demo only; live mode shows real weather)
    - the GEAR (corner of the weather card): opens SETTINGS (brightness, clock format,
                            score rotation, stock refresh). Changes are saved in flash.
    - a STOCK tile        : opens the A-Z keyboard (DEL / CLR / ESC / OK); tickers are saved in flash
    - a SPORTS tile       : jumps to its next game (they also scroll by themselves)

  All stocks, scores, weather, calendar and news shown here are SAMPLE data.

  TFT_eSPI notes: use the same User_Setup you already use for your other CYD sketches.
  LOAD_GFXFF must be enabled (it is by default) for the FreeSans fonts used here.
*/

#include "config.h"      // your personal settings live in this tab (WiFi, location, demo on/off)
#ifndef CAL_URL
#define CAL_URL ""       // optional Google Calendar link (see calendar_feed.gs); empty = show news instead
#endif
#ifndef WX_REFRESH_MS
#define WX_REFRESH_MS 300000UL   // how often the weather is fetched (5 minutes); config.h can set its own
#endif
#ifndef NEWS_URL
#define NEWS_URL "https://feeds.npr.org/1001/rss.xml"   // any RSS news feed; "" = no news
#endif
#ifndef FINNHUB_KEY
#define FINNHUB_KEY ""   // optional free key for live stock prices: add  #define FINNHUB_KEY "yourkey"  to config.h
#endif

// ---- online software updates (Settings, Update) ----
// FW_BUILD is a whole number that goes up by one with every release you publish; FW_VERSION is the name people see.
// The clock looks for two files at UPDATE_BASE_URL:  version.txt  and  firmware.bin  (see the release notes in the guide).
// Leave the YOUR_NAME / YOUR_REPO placeholder as it is and the clock simply says updates are not set up.
#ifndef FW_BUILD
#define FW_BUILD 5
#endif
#ifndef FW_VERSION
#define FW_VERSION "1.4"
#endif
#ifndef UPDATE_BASE_URL
#define UPDATE_BASE_URL "https://github.com/Lnchbx3/theBox-firmware/releases/latest/download/"
#endif

#include <SPI.h>
#include <time.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>
#if !DEMO_MODE
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
using fs::FS;                // TFT_eSPI hides this name, but the web server library needs it
#include <WebServer.h>        // phone setup page
#include <Update.h>           // software updates from the phone setup page
#include <DNSServer.h>
#include <esp_system.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif
#include <ArduinoJson.h>      // install "ArduinoJson" (version 7) from the Library Manager
#endif

// ---------------- pins (standard CYD) ----------------
#define TOUCH_CS    33
#define TOUCH_IRQ   36
#define TOUCH_CLK   25
#define TOUCH_MOSI  32
#define TOUCH_MISO  39
#define BACKLIGHT   21

// Baseline alignment keeps big numbers sitting on a true baseline.
// (Very old TFT_eSPI versions lack these names, so fall back to the bottom datums.)
#ifndef L_BASELINE
#define L_BASELINE BL_DATUM
#define R_BASELINE BR_DATUM
#define C_BASELINE BC_DATUM
#endif

TFT_eSPI tft = TFT_eSPI();

// All drawing goes through "gfx". Normally it draws straight onto the screen. The Thanksgiving animation points it at an
// off-screen sprite instead (the picture is built there, then sent to the screen in one go, so nothing flickers).
struct Gfx {
  TFT_eSPI* t; int ox, oy;                                   // where it draws, and the screen position of that surface's top-left corner
  void target(TFT_eSPI* tt, int x, int y) { t = tt; ox = x; oy = y; }
  bool onScreen() { return t == &tft; }
  static uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
  void init() { tft.init(); }
  void setRotation(uint8_t r) { tft.setRotation(r); }
  void setViewport(int32_t x, int32_t y, int32_t w, int32_t h, bool d = true) { tft.setViewport(x, y, w, h, d); }
  void resetViewport() { tft.resetViewport(); }
  void fillScreen(uint32_t c) { if (onScreen()) tft.fillScreen(c); else ((TFT_eSprite*)t)->fillSprite(c); }
  void setTextColor(uint16_t f) { t->setTextColor(f); }
  void setTextColor(uint16_t f, uint16_t b) { t->setTextColor(f, b); }
  void setTextDatum(uint8_t d) { t->setTextDatum(d); }
  void setTextSize(uint8_t z) { t->setTextSize(z); }
  void setTextFont(uint8_t f) { t->setTextFont(f); }
  void setFreeFont(const GFXfont* f) { t->setFreeFont(f); }
  int16_t drawString(const String& s, int32_t x, int32_t y) { return t->drawString(s, x - ox, y - oy); }
  int16_t drawString(const char* s, int32_t x, int32_t y) { return t->drawString(s, x - ox, y - oy); }
  int16_t drawString(const String& s, int32_t x, int32_t y, uint8_t f) { return t->drawString(s, x - ox, y - oy, f); }
  int16_t drawString(const char* s, int32_t x, int32_t y, uint8_t f) { return t->drawString(s, x - ox, y - oy, f); }
  int16_t textWidth(const String& s) { return t->textWidth(s); }
  int16_t textWidth(const char* s) { return t->textWidth(s); }
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { t->fillRect(x - ox, y - oy, w, h, c); }
  void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { t->drawRect(x - ox, y - oy, w, h, c); }
  void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { t->fillRoundRect(x - ox, y - oy, w, h, r, c); }
  void drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { t->drawRoundRect(x - ox, y - oy, w, h, r, c); }
  void fillCircle(int32_t x, int32_t y, int32_t r, uint32_t c) { t->fillCircle(x - ox, y - oy, r, c); }
  void drawCircle(int32_t x, int32_t y, int32_t r, uint32_t c) { t->drawCircle(x - ox, y - oy, r, c); }
  void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t c) { t->fillTriangle(x0 - ox, y0 - oy, x1 - ox, y1 - oy, x2 - ox, y2 - oy, c); }
  void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t c) { t->drawLine(x0 - ox, y0 - oy, x1 - ox, y1 - oy, c); }
  void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t c) { t->drawFastHLine(x - ox, y - oy, w, c); }
  void drawPixel(int32_t x, int32_t y, uint32_t c) { t->drawPixel(x - ox, y - oy, c); }
  void fillEllipse(int32_t x, int32_t y, int32_t rx, int32_t ry, uint32_t c) { t->fillEllipse(x - ox, y - oy, rx, ry, c); }
  void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t c) { t->drawFastVLine(x - ox, y - oy, h, c); }
  void pushSpr(TFT_eSprite& sp, int32_t x, int32_t y) { if (onScreen()) sp.pushSprite(x, y); else sp.pushToSprite((TFT_eSprite*)t, x - ox, y - oy); }
};
Gfx gfx = {&tft, 0, 0};
SPIClass touchSPI(VSPI);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);
Preferences prefs;

// ---------------- settings kept on the board ----------------
// config.h gives the starting values; anything saved from the phone setup page overrides them.
char cfgSsid[33], cfgPass[65], cfgLoc[40], cfgCC[3], cfgTz[48], cfgCal[200], cfgNews[160], cfgKey[48];
bool cfgF = true;                          // true = Fahrenheit
uint8_t cfgPill = 1;                       // 0 = calendar (news if no calendar), 1 = news only (the default), 2 = strip hidden
float cfgLat = 0, cfgLon = 0;
char cfgPlace[24] = "";                    // name of the place the weather is for (shown on the weather card)
char wxSrc[12] = "";                       // weather station the temperature came from ("" = the forecast model)
char wxNwsId[12] = "";                     // (set by fetchNws when a station report is used)
int wxModelT = -999;                       // what the forecast model said, for comparing (shown on the ZIP screen)
// The six tiles are numbered 0-5: row 1 = 0,1,2 and row 2 = 3,4,5. Each one can show any widget.
enum TileType : uint8_t { TT_SPORTS, TT_STOCK, TT_SUN, TT_AIR, TT_WORLD, TT_N };
uint8_t cfgType[6] = {TT_SPORTS, TT_SPORTS, TT_SPORTS, TT_SUN, TT_AIR, TT_WORLD};
uint8_t cfgAlt[6]  = {0, 0, 0, 0, 0, 0};   // sports: off-season fill, 0 = countdown, else stand-in (1 + index in ALTS)
uint8_t cfgSlot[6] = {0, 0, 0, 0, 0, 0};   // sports: league, 0 = default (MLB / NFL / NHL by column), else 1 + index in ALTS
uint8_t cfgCity[6] = {0, 0, 0, 0, 0, 0};   // world clock: index in WORLD
uint8_t prevType[6] = {TT_STOCK, TT_STOCK, TT_STOCK, TT_SPORTS, TT_SPORTS, TT_SPORTS};   // types when the Customize screen was opened
bool    layoutDirty = false;               // set when a tile was changed on the Customize screen
bool    pillRefresh = false;               // set when the strip mode (calendar / news / off) was changed

// Leagues a sports tile can show (ESPN scoreboard paths). s..e = rough season window and kick = opening day,
// both as month*100+day. Outside the window the tile shows a countdown or your stand-in league.
struct Alt { const char* name; const char* path; short s; short e; short kick; };
const Alt ALTS[] = {
  {"NBA",   "basketball/nba",                    1021,  620, 1021},
  {"MLS",   "soccer/usa.1",                       225, 1210,  225},
  {"EPL",   "soccer/eng.1",                       815,  530,  815},
  {"WNBA",  "basketball/wnba",                    515, 1020,  515},
  {"NCAAF", "football/college-football",          829,  115,  829},
  {"NCAAB", "basketball/mens-college-basketball", 1104,  410, 1104},
  {"MLB",   "baseball/mlb",                       326, 1110,  326},
  {"NFL",   "football/nfl",                       909,  220,  909},
  {"NHL",   "hockey/nhl",                        1008,  630, 1008}
};
const int ALT_N = sizeof(ALTS) / sizeof(ALTS[0]);

// cities for the World clock tile (POSIX time zone rules, so daylight saving is handled)
struct City { const char* name; const char* tz; };
const City WORLD[] = {
  {"New York",    "EST5EDT,M3.2.0,M11.1.0"},
  {"Chicago",     "CST6CDT,M3.2.0,M11.1.0"},
  {"Denver",      "MST7MDT,M3.2.0,M11.1.0"},
  {"Los Angeles", "PST8PDT,M3.2.0,M11.1.0"},
  {"Anchorage",   "AKST9AKDT,M3.2.0,M11.1.0"},
  {"Honolulu",    "HST10"},
  {"Sao Paulo",   "<-03>3"},
  {"London",      "GMT0BST,M3.5.0/1,M10.5.0"},
  {"Paris",       "CET-1CEST,M3.5.0,M10.5.0/3"},
  {"Cairo",       "EET-2"},
  {"Dubai",       "<+04>-4"},
  {"Mumbai",      "IST-5:30"},
  {"Bangkok",     "<+07>-7"},
  {"Tokyo",       "JST-9"},
  {"Sydney",      "AEST-10AEDT,M10.1.0,M4.1.0/3"},
  {"Auckland",    "NZST-12NZDT,M9.5.0,M4.1.0/3"}
};
const int WORLD_N = sizeof(WORLD) / sizeof(WORLD[0]);
const char* TYPE_LBL[TT_N] = {"Sports scores", "Stocks", "Sun & moon", "Air quality", "World clock"};
const char* DEF_TICK[6] = {"AAPL", "MSFT", "NVDA", "AMZN", "TSLA", "GOOG"};

// tile choices (both demo and live)
void loadLayout() {
  static const uint8_t defType[6] = {TT_SPORTS, TT_SPORTS, TT_SPORTS, TT_SUN, TT_AIR, TT_WORLD};   // factory-fresh layout: no accounts needed
  for (int i = 0; i < 6; i++) {
    char k[8];
    snprintf(k, sizeof k, "ty%d", i);  cfgType[i] = prefs.getUChar(k, defType[i]);
    if (cfgType[i] >= TT_N) cfgType[i] = defType[i];
    snprintf(k, sizeof k, "alt%d", i); cfgAlt[i]  = prefs.getUChar(k, 0);
    snprintf(k, sizeof k, "slot%d", i); cfgSlot[i] = prefs.getUChar(k, 0);
    snprintf(k, sizeof k, "wc%d", i);  cfgCity[i] = prefs.getUChar(k, 0);
  }
}

#if !DEMO_MODE
void loadConfig() {
  strlcpy(cfgSsid, prefs.getString("ssid", WIFI_SSID).c_str(), sizeof cfgSsid);
  strlcpy(cfgPass, prefs.getString("pass", WIFI_PASS).c_str(), sizeof cfgPass);
  strlcpy(cfgLoc,  prefs.getString("loc", "").c_str(),         sizeof cfgLoc);
  strlcpy(cfgCC,   prefs.getString("cc", "US").c_str(),        sizeof cfgCC);
  strlcpy(cfgTz,   prefs.getString("tz", TZ_MOUNTAIN).c_str(), sizeof cfgTz);
  strlcpy(cfgCal,  prefs.getString("cal", CAL_URL).c_str(),    sizeof cfgCal);
  strlcpy(cfgNews, prefs.getString("news", NEWS_URL).c_str(),  sizeof cfgNews);
  strlcpy(cfgKey,  prefs.getString("key", FINNHUB_KEY).c_str(), sizeof cfgKey);
  cfgF    = prefs.getBool("f", WX_FAHRENHEIT);
  cfgPill = prefs.getUChar("pill", 1);                      // factory-fresh: news headlines under the time
  cfgLat  = prefs.getFloat("lat", WX_LAT);
  cfgLon  = prefs.getFloat("lon", WX_LON);
  strlcpy(cfgPlace, prefs.getString("place", "").c_str(), sizeof cfgPlace);
}
bool hasWifiCreds() { return cfgSsid[0] && strcmp(cfgSsid, "YOUR_WIFI_NAME") != 0; }
bool calEnabled()   { return cfgCal[0] && cfgPill == 0; }
#endif

// ---------------- layout (the design at 640x480, halved) ----------------
const int PAD = 12;
const int LEFT_W = 189;                    // clock column width
const int WX = 208, WW = 100;              // weather card
const int ROW1_Y = 12, ROW1_H = 85;
const int PILL_Y = 81, PILL_H = 16;        // calendar / news pill (bottom of the clock column)
const int ROW2_Y = 104, ROW2_H = 56;       // stock tiles
const int ROW3_Y = 167, ROW3_H = 61;       // sports tiles
const int TILE_W = 94, TILE_GAP = 6, TILE_X0 = 13;

// ---------------- colors (day / night) ----------------
struct Palette { uint16_t bg, panel, text, muted, accent, up, down, pink, cloud, rain; };
Palette P;
bool isDay = false;

// colour schemes: per scheme, [0]=night [1]=day, each {background, panel, text, muted, accent} as R,G,B
const int SCHEME_N = 6;
const char* SCHEME_LBL[SCHEME_N] = {"Classic", "Ocean", "Forest", "Rose", "Grape", "Graphite"};
const uint8_t SCHEME_RGB[SCHEME_N][2][5][3] = {
  { { {14,20,32}, {30,42,66}, {242,245,250}, {154,167,189}, {255,180,84} },        // Classic
    { {233,238,245}, {255,255,255}, {20,33,58}, {85,98,122}, {180,95,0} } },
  { { {0,28,48}, {0,66,104}, {235,250,255}, {130,190,215}, {0,229,255} },          // Ocean
    { {186,230,245}, {240,252,255}, {0,40,64}, {30,100,130}, {0,120,170} } },
  { { {4,34,18}, {10,78,40}, {240,255,244}, {130,205,150}, {132,255,60} },         // Forest
    { {196,238,200}, {244,255,246}, {6,50,22}, {40,110,60}, {30,120,20} } },
  { { {48,6,30}, {110,20,66}, {255,240,248}, {230,150,190}, {255,105,180} },       // Rose
    { {255,205,225}, {255,244,249}, {70,6,40}, {150,50,100}, {214,0,110} } },
  { { {28,6,64}, {68,26,138}, {248,242,255}, {190,160,240}, {216,120,255} },       // Grape
    { {221,205,250}, {246,242,255}, {36,10,80}, {100,60,170}, {118,30,230} } },
  { { {12,12,12}, {36,36,36}, {240,240,240}, {150,150,150}, {230,230,230} },       // Graphite
    { {236,236,236}, {255,255,255}, {17,17,17}, {100,100,100}, {40,40,40} } }
};
int cfgScheme = 0;

void setPalette(bool day) {
  isDay = day;
  const uint8_t (*c)[3] = SCHEME_RGB[cfgScheme < SCHEME_N ? cfgScheme : 0][day ? 1 : 0];
  P.bg     = gfx.color565(c[0][0], c[0][1], c[0][2]);
  P.panel  = gfx.color565(c[1][0], c[1][1], c[1][2]);
  P.text   = gfx.color565(c[2][0], c[2][1], c[2][2]);
  P.muted  = gfx.color565(c[3][0], c[3][1], c[3][2]);
  P.accent = gfx.color565(c[4][0], c[4][1], c[4][2]);
  if (day) {                                               // status colours stay the same in every scheme
    P.up    = gfx.color565(15, 123, 77);
    P.down  = gfx.color565(194, 59, 59);
    P.pink  = gfx.color565(190, 50, 105);
    P.cloud = gfx.color565(120, 135, 160);
    P.rain  = gfx.color565(30, 110, 200);
  } else {
    P.up    = gfx.color565(74, 222, 155);
    P.down  = gfx.color565(255, 138, 138);
    P.pink  = gfx.color565(255, 130, 170);
    P.cloud = gfx.color565(190, 200, 215);
    P.rain  = gfx.color565(90, 170, 255);
  }
}

// ---------------- sample data ----------------
// status: 0 = waiting for first quote, 1 = ok, 2 = unknown ticker, 3 = no Finnhub key
struct Stock { char sym[7]; float price; float pct; float spark[9]; uint8_t nSpark; uint8_t status; float prevClose; bool stale; };
Stock stocks[6];
uint32_t stockNext[6];                                     // when each stock is next due for a quote

const int MAXG = 12;                                      // most games kept per league
struct Game { char away[5]; char home[5]; int awayScore; int homeScore; uint8_t state; char status[12]; };
// state: 0 = upcoming, 1 = live, 2 = final
struct League { const char* name; const char* path; Game games[MAXG]; uint8_t n; uint8_t idx; uint32_t last; uint32_t nextFetch;
                const char* showName; const char* showPath;   // stand-in league while off-season (nullptr = own league)
                bool off; int16_t daysTo; };                  // off-season flag and days until the season starts
#if DEMO_MODE
League leagues[6] = {
  {"MLB", "baseball/mlb", { {"LAD","PHI",4,2,2,"FINAL"}, {"NYY","HOU",1,1,1,"B6"}, {"ATL","SD",0,0,0,"7:08P"} }, 3, 0, 0, 0},
  {"NFL", "football/nfl", { {"SEA","SF",17,20,1,"Q3 8:41"}, {"KC","DEN",24,20,2,"FINAL"}, {"GB","DET",0,0,0,"Sun 11:00A"} }, 3, 0, 0, 0},
  {"NHL", "hockey/nhl",   { {"DAL","MIN",0,0,0,"Tue 7:00P"}, {"COL","VGK",3,2,2,"FINAL"}, {"BOS","TOR",2,3,1,"P2 6:10"} }, 3, 0, 0, 0},
  {"MLB", "baseball/mlb", { {"LAD","PHI",4,2,2,"FINAL"}, {"NYY","HOU",1,1,1,"B6"}, {"ATL","SD",0,0,0,"7:08P"} }, 3, 0, 0, 0},
  {"NFL", "football/nfl", { {"SEA","SF",17,20,1,"Q3 8:41"}, {"KC","DEN",24,20,2,"FINAL"}, {"GB","DET",0,0,0,"Sun 11:00A"} }, 3, 0, 0, 0},
  {"NHL", "hockey/nhl",   { {"DAL","MIN",0,0,0,"Tue 7:00P"}, {"COL","VGK",3,2,2,"FINAL"}, {"BOS","TOR",2,3,1,"P2 6:10"} }, 3, 0, 0, 0}
};
#else
League leagues[6] = {                                     // filled in from the internet
  {"MLB", "baseball/mlb", {}, 0, 0, 0, 0},
  {"NFL", "football/nfl", {}, 0, 0, 0, 0},
  {"NHL", "hockey/nhl",   {}, 0, 0, 0, 0},
  {"MLB", "baseball/mlb", {}, 0, 0, 0, 0},
  {"NFL", "football/nfl", {}, 0, 0, 0, 0},
  {"NHL", "hockey/nhl",   {}, 0, 0, 0, 0}
};
#endif

// weather: 0 sunny, 1 partly cloudy, 2 cloudy, 3 rain, 4 snow, 5 storm
struct Weather { int temp, hi, lo; uint8_t cond; };
Weather wx = {58, 71, 44, 1};
bool wxNight = false;                      // set from the weather feed (after sunset where you are)
const char* WX_TEXT[] = {"Sunny", "Partly cloudy", "Cloudy", "Rain", "Snow", "Storms"};

// strip under the clock: 0 appointment, 1 birthday, 3 news headline
const int MAXCAL = 8;
struct CalItem { uint8_t kind; char title[64]; char when[16]; };
CalItem cal[MAXCAL] = {                                   // sample items (live mode replaces these)
  {0, "Dentist appointment",              "Tue 9:30a"},
  {1, "Sam's birthday",                   "Sat Oct 24"},
  {3, "Top headline from your news feed", "1/8"}
};
uint8_t calN = 3;
uint8_t calIdx = 0;

// Holiday shown beside the date, TODAY ONLY (nullptr = none today).
// Worked out on the device by holidayFor() - no key, no internet needed.
const char* holiday = nullptr;

const char* DAYS[]   = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
const char* MONTHS[] = {"January","February","March","April","May","June","July","August","September","October","November","December"};

// ---------------- app state ----------------
enum Mode : uint8_t { MODE_MAIN, MODE_KEYBOARD, MODE_SETTINGS, MODE_SETUP, MODE_LAYOUT, MODE_NEWS, MODE_UPDATE, MODE_ZIP };
Mode mode = MODE_MAIN;
bool sleepMode = false;            // dark room: big clock + weather only, dimmed, with pixel shift
void drawSleep();
bool xmasSnow(); bool xmLightsOn(); void xmasSnowCap(int s); void xmasGround(float gx); void xmDrawLights(); void xmasNyeStarted();   // December lights + Christmas snow (further down)
void setBacklight(int pct);          // defined further down
String kbText;
int kbTile = 0;
int lastMinute = -1;

// How long each sports tile shows a game before moving to the next (milliseconds).
// Saved in flash under "rot". The Settings screen will offer 5 / 10 / 15 / 30 seconds.
uint32_t scoreRotateMs = 10000;

// How often live stock prices refresh (milliseconds). Saved in flash under "stk".
// The Settings screen steps through 1, 3, 5, 15, 30 minutes, 1 hour, 4 hours, 24 hours.
// Used once live prices are added.
uint32_t stockRefreshMs = 300000;

// ---- settings: choices and the one currently picked (saved in flash) ----
const uint32_t SCORE_OPTS[] = {5000, 10000, 15000, 30000};
const char*    SCORE_LBL[]  = {"5 sec", "10 sec", "15 sec", "30 sec"};
const uint32_t STOCK_OPTS[] = {60000UL, 180000UL, 300000UL, 900000UL, 1800000UL, 3600000UL, 14400000UL, 86400000UL};
const char*    STOCK_LBL[]  = {"1 min", "3 min", "5 min", "15 min", "30 min", "1 hour", "4 hours", "24 hours"};
const uint8_t  BRI_OPTS[]   = {20, 40, 60, 80, 100};
const int SCORE_N = sizeof(SCORE_OPTS) / sizeof(SCORE_OPTS[0]);
const int STOCK_N = sizeof(STOCK_OPTS) / sizeof(STOCK_OPTS[0]);
const int BRI_N   = sizeof(BRI_OPTS) / sizeof(BRI_OPTS[0]);
int  scoreIdx = 1;          // 10 sec
int  stockIdx = 2;          // 5 min
int  briIdx   = BRI_N - 1;  // 100 %
bool use24h   = false;

// ---------------- font helpers ----------------
void useSmall() { gfx.setFreeFont(NULL); gfx.setTextFont(1); gfx.setTextSize(1); }
void useFree(const GFXfont* f) { gfx.setFreeFont(f); gfx.setTextSize(1); }

String fitText(String s, int maxW) {
  if (gfx.textWidth(s) <= maxW) return s;
  while (s.length() > 1 && gfx.textWidth(s + "..") > maxW) s.remove(s.length() - 1);
  return s + "..";
}

// ---------------- sample quote generator (until live data) ----------------
void sampleQuote(int idx) {
  Stock &s = stocks[idx];
  uint32_t h = 2166136261u;
  for (const char* c = s.sym; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
  s.price = 20.0f + (h % 48000) / 100.0f;
  s.pct = ((int)((h >> 8) % 600) - 280) / 100.0f;
  bool up = s.pct >= 0;
  s.nSpark = 9; s.status = 1;
  for (int i = 0; i < 9; i++) {
    float t = i / 8.0f;
    float wob = ((h >> (i * 3)) & 7) / 14.0f;
    s.spark[i] = (up ? t : 1.0f - t) + wob;
  }
}

void setTicker(int i, const String &t) {
  strlcpy(stocks[i].sym, t.c_str(), sizeof(stocks[i].sym));
#if DEMO_MODE
  sampleQuote(i);
#else
  Stock &s = stocks[i];                                    // live: blank until the first quote arrives
  s.price = 0; s.pct = 0; s.nSpark = 0; s.prevClose = 0; s.stale = false;
  s.status = cfgKey[0] ? 0 : 3;
  stockNext[i] = 0;                                        // fetch it right away
#endif
}

// ---------------- time ----------------
// TESTING ONLY: to see a holiday show without waiting for the date, remove the two slashes below and set the date and time you want.
// The clock then runs from that moment (a few seconds before an hour or before midnight is handy). Put the slashes back when you're done.
// #define TEST_CLOCK "2026-12-31 23:59:20"
// (time is held in the standard "tm" structure from <time.h>)

#if DEMO_MODE
long demoOffset = 0;                                       // seconds added by tapping the time
bool timeValid() { return true; }
tm nowTime() {
  static time_t demoBase = 0;
  if (!demoBase) {                                         // demo starts at Tue Oct 13 2026, 8:07 PM
    tm b = {};
    b.tm_year = 126; b.tm_mon = 9; b.tm_mday = 13; b.tm_hour = 20; b.tm_min = 7;
#ifdef TEST_CLOCK
    int ty, tmo, td, th, tmi, ts_;
    if (sscanf(TEST_CLOCK, "%d-%d-%d %d:%d:%d", &ty, &tmo, &td, &th, &tmi, &ts_) == 6) { b.tm_year = ty - 1900; b.tm_mon = tmo - 1; b.tm_mday = td; b.tm_hour = th; b.tm_min = tmi; b.tm_sec = ts_; }
#endif
    demoBase = mktime(&b);
  }
  tm n;
  time_t s = demoBase + millis() / 1000 + demoOffset;
  localtime_r(&s, &n);
  return n;
}
#else
bool timeValid() { return time(nullptr) > 1700000000; }    // true once NTP has set the clock
tm nowTime() {
  tm n;
  time_t s = time(nullptr);
#ifdef TEST_CLOCK
  static long testOff = 0; static bool testInit = false;
  if (!testInit && s > 1700000000) {                       // once the real time is known, shift it to the test moment
    tm b = {}; int ty, tmo, td, th, tmi, ts_;
    if (sscanf(TEST_CLOCK, "%d-%d-%d %d:%d:%d", &ty, &tmo, &td, &th, &tmi, &ts_) == 6) {
      b.tm_year = ty - 1900; b.tm_mon = tmo - 1; b.tm_mday = td; b.tm_hour = th; b.tm_min = tmi; b.tm_sec = ts_; b.tm_isdst = -1;
      testOff = (long)(mktime(&b) - s);
    }
    testInit = true;
  }
  s += testOff;
#endif
  localtime_r(&s, &n);
  return n;
}
#endif

// ---------------- live weather (Open-Meteo: free, no key) ----------------
#if !DEMO_MODE
// Open-Meteo reports a "WMO weather code"; fold it into our six icons.
uint8_t wmoToCond(int c) {
  if (c <= 1) return 0;                                   // clear / mostly clear
  if (c == 2) return 1;                                   // partly cloudy
  if (c == 3 || c == 45 || c == 48) return 2;             // overcast / fog
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return 4;   // snow
  if (c >= 95) return 5;                                  // thunderstorm
  return 3;                                               // drizzle / rain / showers
}

// reads the number that follows `key`, searching from position `from`
bool grabNumber(const String &s, int from, const char* key, float &out) {
  int k = s.indexOf(key, from);
  if (k < 0) return false;
  out = s.substring(k + strlen(key)).toFloat();
  return true;
}

void urlEncode(const char* in, char* out, size_t n) {
  size_t o = 0;
  for (; *in && o + 4 < n; in++) {
    unsigned char c = (unsigned char)*in;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out[o++] = (char)c;
    else { snprintf(out + o, 4, "%%%02X", c); o += 3; }
  }
  out[o] = 0;
}

// Turns the "city or ZIP" typed on the setup page into coordinates (once; again only if the text changes).
bool resolveLocation() {
  if (!cfgLoc[0]) return true;                            // no text: keep the coordinates from config.h
  char want[64];
  snprintf(want, sizeof want, "%s|%s", cfgLoc, cfgCC);
  if (cfgPlace[0] && prefs.getString("locKey", "") == String(want)) return true;   // (no saved place name yet: look it up once more to get it)

  // A US ZIP code: the city-name search doesn't know ZIPs, so ask a ZIP lookup (free, no key) first.
  bool zip = (strlen(cfgLoc) == 5);
  for (int i = 0; i < 5 && zip; i++) if (!isdigit((unsigned char)cfgLoc[i])) zip = false;
  if (zip && (!cfgCC[0] || !strcasecmp(cfgCC, "US"))) {
    char zurl[60];
    snprintf(zurl, sizeof zurl, "https://api.zippopotam.us/us/%s", cfgLoc);
    WiFiClientSecure zc;
    zc.setInsecure();
    HTTPClient zh;
    zh.setTimeout(8000);
    if (zh.begin(zc, zurl) && zh.GET() == 200) {
      String zb = zh.getString();
      zh.end();
      JsonDocument zd;
      if (!deserializeJson(zd, zb)) {
        float zla = zd["places"][0]["latitude"].as<float>();
        float zlo = zd["places"][0]["longitude"].as<float>();
        if (zla != 0 && zlo != 0) {
          cfgLat = zla; cfgLon = zlo;
          prefs.putFloat("lat", zla);
          prefs.putFloat("lon", zlo);
          prefs.putString("locKey", want);
          strlcpy(cfgPlace, (const char*)(zd["places"][0]["place name"] | ""), sizeof cfgPlace);
          prefs.putString("place", cfgPlace);
          Serial.printf("ZIP %s = %.3f, %.3f\n", cfgLoc, zla, zlo);
          return true;
        }
      }
    } else {
      zh.end();
    }
  }

  char enc[100], url[260];
  urlEncode(cfgLoc, enc, sizeof enc);
  snprintf(url, sizeof url, "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json%s%s",
           enc, cfgCC[0] ? "&countryCode=" : "", cfgCC);
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) { Serial.printf("Location HTTP %d\n", code); http.end(); return false; }
  String body = http.getString();
  http.end();
  float la, lo;
  if (!grabNumber(body, 0, "\"latitude\":", la) || !grabNumber(body, 0, "\"longitude\":", lo)) {
    Serial.printf("Location \"%s\" not found - try the city name\n", cfgLoc);   // (ZIPs: US only)
    return false;
  }
  cfgLat = la; cfgLon = lo;
  prefs.putFloat("lat", la);
  prefs.putFloat("lon", lo);
  prefs.putString("locKey", want);
  strlcpy(cfgPlace, cfgLoc, sizeof cfgPlace);                // a typed city name is its own place name
  prefs.putString("place", cfgPlace);
  Serial.printf("Location \"%s\" = %.3f, %.3f\n", cfgLoc, la, lo);
  return true;
}

bool fetchNws(int *cond, float *tempC);                    // defined further down (US National Weather Service)

bool fetchWeather() {
  resolveLocation();
  if (WiFi.status() != WL_CONNECTED) return false;
  char url[300];
  snprintf(url, sizeof url,
    "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
    "&current=temperature_2m,weather_code,is_day&daily=temperature_2m_max,temperature_2m_min"
    "&temperature_unit=%s&timezone=auto&forecast_days=1",
    cfgLat, cfgLon, cfgF ? "fahrenheit" : "celsius");

  WiFiClientSecure client;
  client.setInsecure();                                   // public weather data, so no certificate check
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) { Serial.printf("Weather HTTP %d\n", code); http.end(); return false; }
  String body = http.getString();
  http.end();

  int cur = body.indexOf("\"current\":{");
  int day = body.indexOf("\"daily\":{");
  float t, c, hi, lo, dayFlag = 1;
  if (cur < 0 || day < 0 ||
      !grabNumber(body, cur, "\"temperature_2m\":", t) ||
      !grabNumber(body, cur, "\"weather_code\":", c) ||
      !grabNumber(body, day, "\"temperature_2m_max\":[", hi) ||
      !grabNumber(body, day, "\"temperature_2m_min\":[", lo)) {
    Serial.println("Weather: could not read reply");
    return false;
  }
  wx.temp = (int)lroundf(t);
  wx.hi   = (int)lroundf(hi);
  wx.lo   = (int)lroundf(lo);
  wx.cond = wmoToCond((int)c);
  grabNumber(body, cur, "\"is_day\":", dayFlag);        // 0 after sunset at your location
  wxNight = (dayFlag < 0.5f);
  Serial.printf("Weather: %d now, H %d L %d, code %d\n", wx.temp, wx.hi, wx.lo, (int)c);
  wxModelT = wx.temp;
  wxSrc[0] = 0;

  // In the US, what a nearby weather station actually reports beats the model's guess.
  int nc = -1;
  float ntc = -999;
  if (fetchNws(&nc, &ntc)) {
    if (nc >= 0) wx.cond = (uint8_t)nc;
    if (ntc > -100) { wx.temp = (int)lroundf(cfgF ? ntc * 9.0f / 5.0f + 32.0f : ntc); strlcpy(wxSrc, wxNwsId, sizeof wxSrc); }
    Serial.printf("Weather: station report used -> %d now, icon %d\n", wx.temp, wx.cond);
  }
  return true;
}
#endif

// ---------------- live sports (ESPN's public scoreboard feed: no key) ----------------
#if !DEMO_MODE
// days since 1970-01-01 for a calendar date (so we can turn the feed's UTC start time into local time)
long daysFromCivil(int y, int m, int d) {
  y -= (m <= 2);
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + doe - 719468L;
}

time_t parseIsoUtc(const char* s) {                       // "2026-10-05T23:00Z"
  int Y, M, D, h, mi;
  if (sscanf(s, "%d-%d-%dT%d:%d", &Y, &M, &D, &h, &mi) != 5) return 0;
  return (time_t)(daysFromCivil(Y, M, D) * 86400L + h * 3600L + mi * 60L);
}

void fmtStartTime(time_t t, char* out, size_t n) {        // "7:08P" today, "Tue 7:30P" other days
  static const char* WD[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  tm lt; localtime_r(&t, &lt);
  tm nw = nowTime();
  int h = lt.tm_hour % 12; if (h == 0) h = 12;
  char ap = lt.tm_hour < 12 ? 'A' : 'P';
  char hm[8];
  if (lt.tm_yday == nw.tm_yday && lt.tm_year == nw.tm_year) {
    snprintf(out, n, "%d:%02d%c", h, lt.tm_min, ap);
  } else {
    snprintf(hm, sizeof hm, "%d:%02d%c", h, lt.tm_min, ap);
    snprintf(out, n, "%s %s", WD[lt.tm_wday], hm);
  }
}

void upperCopy(char* dst, size_t n, const char* src) {
  size_t i = 0;
  for (; i + 1 < n && src[i]; i++) dst[i] = toupper((unsigned char)src[i]);
  dst[i] = 0;
}

// The status has to fit beside the league name (about 8 characters), so shorten the long ones.
void shortStatus(char* s) {
  if (!strncasecmp(s, "End of ", 7)) memmove(s + 4, s + 7, strlen(s + 7) + 1);   // "End of 2nd" -> "End 2nd"
  else if (!strcasecmp(s, "Halftime")) strcpy(s, "Half");
  else if (!strcasecmp(s, "Postponed")) strcpy(s, "PPD");
  else if (!strcasecmp(s, "Rain Delay") || !strcasecmp(s, "Delayed")) strcpy(s, "Delay");
  else if (!strcasecmp(s, "Suspended")) strcpy(s, "Susp");
  else if (!strcasecmp(s, "Canceled") || !strcasecmp(s, "Cancelled")) strcpy(s, "Cncl");
  else if (strlen(s) > 8) s[8] = 0;
}

// ---- off-season handling ----
bool seasonOpenIdx(int ai, int md) {
  int a = ALTS[ai].s, e = ALTS[ai].e;
  return a <= e ? (md >= a && md <= e) : (md >= a || md <= e);
}
void updateSeason(int li) {
  League &L = leagues[li];
  int hi = (cfgSlot[li] > 0 && cfgSlot[li] <= ALT_N) ? cfgSlot[li] - 1 : 6 + (li % 3);   // this tile's own league
  tm n = nowTime();
  int y = n.tm_year + 1900;
  long today = daysFromCivil(y, n.tm_mon + 1, n.tm_mday);
  bool off = !seasonOpenIdx(hi, (n.tm_mon + 1) * 100 + n.tm_mday);
  const char* wantName = nullptr;
  const char* wantPath = nullptr;
  if (off) {
    int k = ALTS[hi].kick;
    long start = daysFromCivil(y, k / 100, k % 100);
    if (start < today) start = daysFromCivil(y + 1, k / 100, k % 100);
    L.daysTo = (int16_t)(start - today);
    if (cfgAlt[li] > 0 && cfgAlt[li] <= ALT_N) {
      wantName = ALTS[cfgAlt[li] - 1].name;
      wantPath = ALTS[cfgAlt[li] - 1].path;
    }
  }
  bool homeChanged = (L.path != ALTS[hi].path);
  if (homeChanged || off != L.off || wantPath != L.showPath) {   // league, season or stand-in changed: start fresh
    L.name = ALTS[hi].name;
    L.path = ALTS[hi].path;
    L.off = off;
    L.showName = wantName;
    L.showPath = wantPath;
    L.n = 0; L.idx = 0; L.last = 0; L.nextFetch = 0;
  }
}

// Turns the (filtered) feed into our compact game list for league li (0 MLB, 1 NFL, 2 NHL).
// Order: live games first, then upcoming, then finished.
void loadGames(JsonDocument &doc, int li) {
  League &L = leagues[li];
  static const uint8_t order[3] = {1, 0, 2};
  uint8_t cnt = 0;
  JsonArray events = doc["events"];
  for (int p = 0; p < 3; p++) {
    for (JsonObject e : events) {
      if (cnt >= MAXG) break;
      const char* st = e["status"]["type"]["state"] | "";
      uint8_t state = !strcmp(st, "in") ? 1 : (!strcmp(st, "post") ? 2 : 0);
      if (state != order[p]) continue;

      Game g = {};
      g.state = state;
      bool gotAway = false, gotHome = false;
      for (JsonObject c : e["competitions"][0]["competitors"].as<JsonArray>()) {
        const char* ha = c["homeAway"] | "";
        const char* ab = c["team"]["abbreviation"] | "?";
        int sc = c["score"].as<int>();                    // the feed sends scores as text ("3")
        if (!strcmp(ha, "home"))      { snprintf(g.home, sizeof g.home, "%s", ab); g.homeScore = sc; gotHome = true; }
        else if (!strcmp(ha, "away")) { snprintf(g.away, sizeof g.away, "%s", ab); g.awayScore = sc; gotAway = true; }
      }
      if (!gotAway || !gotHome) continue;

      const char* sd = e["status"]["type"]["shortDetail"] | "";
      const char* nm = e["status"]["type"]["name"] | "";
      int period = e["status"]["period"] | 0;
      const char* clk = e["status"]["displayClock"] | "";
      if (state == 1) {                                   // live
        const char* lp = L.showPath ? L.showPath : L.path;
        bool hockey = strstr(lp, "hockey") != nullptr;
        bool halves = strstr(lp, "mens-college-basketball") != nullptr;
        bool clockSport = hockey || halves || strstr(lp, "football") || strstr(lp, "basketball");
        if (clockSport && strchr(sd, '-')) {              // "8:41 - 3rd"  ->  "Q3 8:41" / "P2 6:10" / "H2 4:10" / "OT 2:00"
          int regular = hockey ? 3 : (halves ? 2 : 4);
          if (period > regular) snprintf(g.status, sizeof g.status, "OT %s", clk);
          else snprintf(g.status, sizeof g.status, "%c%d %s", hockey ? 'P' : (halves ? 'H' : 'Q'), period, clk);
        } else {
          snprintf(g.status, sizeof g.status, "%.10s", sd);    // "Bot 6th", "Halftime", "End 1st"
        }
      } else if (state == 2) {                            // finished: "FINAL", "FINAL/OT", "FINAL/10"
        upperCopy(g.status, sizeof g.status, sd[0] ? sd : "Final");
      } else if (strcmp(nm, "STATUS_SCHEDULED") != 0 && sd[0]) {
        upperCopy(g.status, sizeof g.status, sd);         // "POSTPONED", "DELAYED"...
      } else {
        time_t t = parseIsoUtc(e["date"] | "");
        if (t) fmtStartTime(t, g.status, sizeof g.status);
        else snprintf(g.status, sizeof g.status, "TBD");
      }
      {
        size_t sl = strlen(g.status);
        bool isTime = state == 0 && sl > 0 && (g.status[sl - 1] == 'A' || g.status[sl - 1] == 'P') && strpbrk(g.status, "0123456789");
        if (!isTime) shortStatus(g.status);
      }
      L.games[cnt++] = g;
    }
  }
  L.n = cnt;
  if (L.idx >= cnt) L.idx = 0;
}

// The WiFi stream hands back "nothing yet" whenever the next chunk hasn't arrived, and the JSON reader
// mistakes that for the end of the data (error "IncompleteInput"). This wrapper waits for data instead.
class PatientStream : public Stream {
 public:
  PatientStream(WiFiClient &c, uint32_t timeoutMs = 8000) : c_(c), to_(timeoutMs) {}
  int available() override { return (len_ - pos_) + c_.available(); }
  int peek() override { return fill() ? buf_[pos_] : -1; }
  int read() override { return fill() ? buf_[pos_++] : -1; }
  size_t readBytes(char* out, size_t n) override {
    size_t got = 0;
    while (got < n && fill()) {
      size_t k = len_ - pos_; if (k > n - got) k = n - got;
      memcpy(out + got, buf_ + pos_, k);
      pos_ += k; got += k;
    }
    return got;
  }
  void flush() override {}
  size_t write(uint8_t) override { return 0; }
 private:
  bool fill() {                                           // make sure at least one byte is buffered
    if (pos_ < len_) return true;
    pos_ = len_ = 0;
    uint32_t start = millis();
    while (millis() - start < to_) {
      int a = c_.available();
      if (a > 0) {
        size_t want = (size_t)a < sizeof buf_ ? (size_t)a : sizeof buf_;
        int r = c_.read(buf_, want);
        if (r > 0) { len_ = r; return true; }
      } else if (!c_.connected()) {
        return false;                                     // server finished and everything was read
      } else {
        delay(1);
      }
    }
    return false;                                         // timed out
  }
  WiFiClient &c_;
  uint32_t to_;
  uint8_t buf_[256];
  size_t pos_ = 0, len_ = 0;
};

bool fetchLeague(int li) {
  if (WiFi.status() != WL_CONNECTED || !timeValid()) return false;
  char url[120];
  const char* path = leagues[li].showPath ? leagues[li].showPath : leagues[li].path;
  snprintf(url, sizeof url, "https://site.api.espn.com/apis/site/v2/sports/%s/scoreboard", path);

  WiFiClientSecure client;
  client.setInsecure();                                   // public scores, so no certificate check
  HTTPClient http;
  http.useHTTP10(true);                                   // plain (non-chunked) reply, easier to stream
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) { Serial.printf("Scores HTTP %d (%s)\n", code, leagues[li].name); http.end(); return false; }

  JsonDocument filter;                                    // keep only what we need; the full reply is huge
  deserializeJson(filter,
    "{\"events\":[{\"date\":true,\"status\":{\"displayClock\":true,\"period\":true,"
    "\"type\":{\"state\":true,\"name\":true,\"shortDetail\":true}},"
    "\"competitions\":[{\"competitors\":[{\"homeAway\":true,\"score\":true,\"team\":{\"abbreviation\":true}}]}]}]}");
  JsonDocument doc;
  PatientStream body(http.getStream());
  DeserializationError err = deserializeJson(doc, body,
                                              DeserializationOption::Filter(filter),
                                              DeserializationOption::NestingLimit(50));   // the feed nests deeper than the default 10
  http.end();
  if (err) { Serial.printf("Scores: %s\n", err.c_str()); return false; }

  loadGames(doc, li);
  Serial.printf("Scores: %s has %d games\n", leagues[li].showName ? leagues[li].showName : leagues[li].name, leagues[li].n);
  return true;
}
#endif

// ---------------- US National Weather Service: real observations from the nearest weather station ----------------
#if !DEMO_MODE
// Turns the station's words ("Mostly Clear", "Light Rain") into one of our six icons; -1 = not recognised.
int nwsCond(const char* t) {
  if (strcasestr(t, "thunder")) return 5;
  if (strcasestr(t, "snow") || strcasestr(t, "sleet") || strcasestr(t, "flurr") || strcasestr(t, "ice") || strcasestr(t, "freezing")) return 4;
  if (strcasestr(t, "rain") || strcasestr(t, "drizzle") || strcasestr(t, "shower")) return 3;
  if (strcasestr(t, "partly")) return 1;
  if (strcasestr(t, "clear") || strcasestr(t, "fair") || strcasestr(t, "sunny") || strcasestr(t, "few clouds")) return 0;
  if (strcasestr(t, "overcast") || strcasestr(t, "cloud") || strcasestr(t, "fog") || strcasestr(t, "mist") ||
      strcasestr(t, "haze") || strcasestr(t, "smoke")) return 2;
  return -1;
}

// returns the HTTP code (200 = ok, 0 = could not connect / read)
int nwsGet(const char* url, const char* filterJson, JsonDocument &doc) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(10000);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setUserAgent("ClockDash/1.0 (ESP32 desk clock)");   // the service asks every program to identify itself
  if (!http.begin(client, url)) return 0;
  int code = http.GET();
  if (code != 200) { Serial.printf("NWS HTTP %d\n", code); http.end(); return code; }
  JsonDocument filter;
  deserializeJson(filter, filterJson);
  PatientStream ps(http.getStream());
  DeserializationError err = deserializeJson(doc, ps, DeserializationOption::Filter(filter),
                                             DeserializationOption::NestingLimit(50));
  http.end();
  return err ? 0 : 200;
}

bool fetchNws(int *cond, float *tempC) {
  if (WiFi.status() != WL_CONNECTED || !timeValid()) return false;

  char key[40];
  snprintf(key, sizeof key, "%.3f,%.3f", cfgLat, cfgLon);
  if (prefs.getString("nwsKey", "") != String(key)) {      // new location: find the nearest stations (saved afterwards)
    char url[120];
    snprintf(url, sizeof url, "https://api.weather.gov/points/%.4f,%.4f", cfgLat, cfgLon);
    JsonDocument d1;
    int code = nwsGet(url, "{\"properties\":{\"observationStations\":true}}", d1);
    if (code == 404) { prefs.putString("nwsKey", key); prefs.putString("nwsStn", ""); return false; }   // not in the US
    if (code != 200) return false;
    String listUrl = String(d1["properties"]["observationStations"] | "") + "?limit=3";
    if (listUrl.length() < 20) return false;
    JsonDocument d2;
    if (nwsGet(listUrl.c_str(), "{\"features\":[{\"properties\":{\"stationIdentifier\":true}}]}", d2) != 200) return false;
    String ids;
    for (JsonObject f : d2["features"].as<JsonArray>()) {
      const char* id = f["properties"]["stationIdentifier"] | "";
      if (id[0]) { if (ids.length()) ids += ","; ids += id; }
    }
    prefs.putString("nwsKey", key);
    prefs.putString("nwsStn", ids);
    Serial.printf("NWS stations near you: %s\n", ids.c_str());
  }

  String stns = prefs.getString("nwsStn", "");
  int pos = 0;
  while (pos < (int)stns.length()) {                       // nearest first; use the first one with a fresh report
    int comma = stns.indexOf(',', pos);
    String id = stns.substring(pos, comma < 0 ? stns.length() : comma);
    pos = (comma < 0) ? stns.length() : comma + 1;
    if (!id.length()) continue;

    char url[120];
    snprintf(url, sizeof url, "https://api.weather.gov/stations/%s/observations/latest", id.c_str());
    JsonDocument d;
    if (nwsGet(url, "{\"properties\":{\"textDescription\":true,\"timestamp\":true,\"temperature\":{\"value\":true}}}", d) != 200) continue;
    JsonObject pr = d["properties"];
    const char* txt = pr["textDescription"] | "";
    float tc = pr["temperature"]["value"] | -999.0f;
    time_t ts = parseIsoUtc(pr["timestamp"] | "");
    if (ts && time(nullptr) - ts > 3 * 3600) continue;     // stale report
    int c = txt[0] ? nwsCond(txt) : -1;
    if (c < 0 && tc < -100) continue;
    *cond = c;
    *tempC = tc;
    Serial.printf("NWS %s: \"%s\", %.1f C\n", id.c_str(), txt, tc);
    strlcpy(wxNwsId, id.c_str(), sizeof wxNwsId);
    return true;
  }
  return false;
}
#endif

// ---------------- live stocks (Finnhub quote: needs a free key in config.h) ----------------
#if !DEMO_MODE
// returns 1 = ok, 0 = try again soon, 2 = unknown ticker
int fetchStock(int i) {
  if (WiFi.status() != WL_CONNECTED || !cfgKey[0]) return 0;
  Stock &s = stocks[i];
  char url[200];
  snprintf(url, sizeof url, "https://finnhub.io/api/v1/quote?symbol=%s&token=%s", s.sym, cfgKey);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return 0;
  int code = http.GET();
  if (code != 200) { Serial.printf("Stock HTTP %d (%s)\n", code, s.sym); http.end(); return 0; }
  String body = http.getString();
  http.end();

  float c, pc, o = 0, t = 0;
  if (!grabNumber(body, 0, "\"c\":", c) || !grabNumber(body, 0, "\"pc\":", pc)) {
    Serial.printf("Stock: could not read reply for %s\n", s.sym);
    return 0;
  }
  if (c <= 0) { s.status = 2; Serial.printf("Stock: %s not recognised\n", s.sym); return 2; }
  grabNumber(body, 0, "\"o\":", o);
  grabNumber(body, 0, "\"t\":", t);

  s.status = 1;
  s.price = c;
  s.pct = (pc > 0) ? (c - pc) / pc * 100.0f : 0;           // change vs previous close
  s.stale = (t > 0 && time(nullptr) - (time_t)t > 1800);   // last trade over 30 min ago = market closed

  // sparkline: previous close -> open -> each quote we collect today (a new day starts it over)
  if (s.nSpark == 0 || fabsf(pc - s.prevClose) > 0.0001f) {
    s.prevClose = pc;
    s.spark[0] = pc; s.spark[1] = (o > 0) ? o : pc; s.spark[2] = c; s.nSpark = 3;
  } else if (s.nSpark < 9) {
    s.spark[s.nSpark++] = c;
  } else {
    for (int k = 0; k < 8; k++) s.spark[k] = s.spark[k + 1];
    s.spark[8] = c;
  }
  Serial.printf("Stock: %s %.2f (%+.2f%%)%s\n", s.sym, c, s.pct, s.stale ? " [market closed]" : "");
  return 1;
}

// US air quality index for your location (Open-Meteo air-quality feed, no key). Returns true on success.
extern int aqi;                                            // defined with the air-quality tile below
bool fetchAir() {
  if (WiFi.status() != WL_CONNECTED || (cfgLat == 0 && cfgLon == 0)) return false;
  char url[200];
  snprintf(url, sizeof url, "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.4f&longitude=%.4f&current=us_aqi",
           cfgLat, cfgLon);
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) { Serial.printf("Air quality HTTP %d\n", code); http.end(); return false; }
  String body = http.getString();
  http.end();
  int p = body.indexOf("\"current\":{");                   // skip the units block, which also lists us_aqi
  float v;
  if (p < 0 || !grabNumber(body, p, "\"us_aqi\":", v)) { Serial.println("Air quality: could not read reply"); return false; }
  aqi = (int)lroundf(v);
  Serial.printf("Air quality: US AQI %d\n", aqi);
  return true;
}
#endif

// ---------------- calendar + news for the pill ----------------
#if !DEMO_MODE
const char* holidayFor(const tm &n);                         // defined just below
const int MAXRAW = 12, MAXNEWS = 6;
struct RawEv { long day; int16_t min; char title[48]; };   // min = minutes after midnight, -1 = all-day
RawEv raw[MAXRAW];
uint8_t rawN = 0;
bool calFetched = false, newsTried = false;
char news[MAXNEWS][64];
char newsFull[MAXNEWS][112];                              // whole headline, for the reader screen
char newsSum[MAXNEWS][184];                               // short summary from the feed, for the reader screen
uint8_t newsN = 0;

// turns a day count (days since 1970-01-01) back into year / month / day
void civilFromDays(long z, int &y, int &m, int &d) {
  z += 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097;
  long doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yoe + era * 400 + (m <= 2));
}

// the small font only knows plain ASCII: swap curly quotes / dashes, drop other symbols
void asciiClean(char* dst, size_t n, const char* src) {
  size_t o = 0;
  for (size_t i = 0; src[i] && o + 1 < n; i++) {
    uint8_t c = (uint8_t)src[i];
    if (c < 0x80) {
      dst[o++] = (c < 32) ? ' ' : (char)c;
    } else if (c == 0xE2 && (uint8_t)src[i + 1] == 0x80 && src[i + 2]) {
      uint8_t d = (uint8_t)src[i + 2];
      i += 2;
      if (d == 0x98 || d == 0x99) dst[o++] = '\'';
      else if (d == 0x9C || d == 0x9D) dst[o++] = '"';
      else if (d == 0x93 || d == 0x94) dst[o++] = '-';
      else if (d == 0xA6) { for (int k = 0; k < 3 && o + 1 < n; k++) dst[o++] = '.'; }
      else dst[o++] = '?';
    } else if (c >= 0xC0) {
      dst[o++] = '?';                                     // some other symbol or accented letter
    }                                                     // (0x80-0xBF are follow-on bytes: skipped)
  }
  dst[o] = 0;
}

// RSS titles come wrapped in <![CDATA[ ]]> and/or with &amp; style codes
void decodeTitle(char* s) {
  if (!strncmp(s, "<![CDATA[", 9)) {
    memmove(s, s + 9, strlen(s + 9) + 1);
    char* e = strstr(s, "]]>");
    if (e) *e = 0;
  }
  static const struct { const char* ent; const char* rep; } T[] = {
    {"&quot;", "\""}, {"&apos;", "'"}, {"&#39;", "'"}, {"&#x27;", "'"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "},
    {"&#8217;", "'"}, {"&#8216;", "'"}, {"&#8220;", "\""}, {"&#8221;", "\""}, {"&#8211;", "-"}, {"&#8212;", "-"},
    {"&#8230;", "..."}, {"&amp;", "&"}
  };
  size_t r = 0, w = 0;
  while (s[r]) {
    bool hit = false;
    if (s[r] == '&') {
      for (size_t k = 0; k < sizeof(T) / sizeof(T[0]); k++) {
        size_t L = strlen(T[k].ent);
        if (!strncmp(s + r, T[k].ent, L)) {
          size_t rl = strlen(T[k].rep);
          memcpy(s + w, T[k].rep, rl);
          w += rl; r += L; hit = true;
          break;
        }
      }
    }
    if (!hit) s[w++] = s[r++];
  }
  s[w] = 0;
}

// removes <tags> and doubled spaces (some feeds put HTML in the summary)
void stripTags(char* s) {
  size_t w = 0; bool in = false;
  for (size_t r = 0; s[r]; r++) {
    char c = s[r];
    if (c == '<') { in = true; continue; }
    if (c == '>' && in) { in = false; continue; }
    if (in) continue;
    if (c == ' ' && (w == 0 || s[w - 1] == ' ')) continue;
    s[w++] = c;
  }
  while (w && s[w - 1] == ' ') w--;
  s[w] = 0;
}

// keeps a summary short enough for one screen: cut at a word, add ...
void shortenAt(char* s, size_t maxLen) {
  size_t L = strlen(s);
  if (L <= maxLen) return;
  size_t c = maxLen;
  while (c > maxLen / 2 && s[c] != ' ') c--;
  if (s[c] != ' ') c = maxLen;
  s[c] = 0;
  while (c && (s[c - 1] == ' ' || s[c - 1] == ',' || s[c - 1] == ';' || s[c - 1] == ':')) s[--c] = 0;
  strlcat(s, "...", maxLen + 4);
}

// pulls finished "<item> ... <title>text</title> ... <description>text</description>" entries out of the text collected so far
void newsFeedChunk(String &acc) {
  for (;;) {
    if (newsN >= MAXNEWS) { acc = ""; return; }
    int it = acc.indexOf("<item");
    if (it < 0) { if (acc.length() > 8) acc.remove(0, acc.length() - 8); return; }
    int ts = acc.indexOf("<title", it);
    int gt = (ts < 0) ? -1 : acc.indexOf('>', ts);
    int te = (gt < 0) ? -1 : acc.indexOf("</title>", gt);
    if (te < 0) {
      if (acc.length() > 4000) acc.remove(0, it + 5);     // an item with no title: skip it
      else if (it > 0) acc.remove(0, it);
      return;                                             // wait for more data
    }
    // the summary follows the title, inside the same item
    int ds = acc.indexOf("<description", te);
    int ie = acc.indexOf("</item>", te);
    int dg = -1, de = -1;
    if (ds >= 0 && (ie < 0 || ds < ie)) {
      dg = acc.indexOf('>', ds);
      de = (dg < 0) ? -1 : acc.indexOf("</description>", dg);
      if (de < 0 && acc.length() < 6000) return;          // summary still arriving: wait for more data
    } else if (ds < 0 && ie < 0 && acc.length() < 6000) {
      return;                                             // can't tell yet whether there is a summary
    }
    char tmp[200], clean[64], full[112];
    strlcpy(tmp, acc.substring(gt + 1, te).c_str(), sizeof tmp);
    decodeTitle(tmp);
    asciiClean(clean, sizeof clean, tmp);
    asciiClean(full, sizeof full, tmp);
    char sum[184]; sum[0] = 0;
    if (de >= 0) {
      char dt[420];
      strlcpy(dt, acc.substring(dg + 1, de).c_str(), sizeof dt);
      decodeTitle(dt);
      stripTags(dt);
      asciiClean(sum, sizeof sum - 4, dt);
      stripTags(sum);
      shortenAt(sum, 176);
    }
    if (clean[0]) {
      strlcpy(news[newsN], clean, sizeof news[0]);
      strlcpy(newsFull[newsN], full, sizeof newsFull[0]);
      strlcpy(newsSum[newsN], sum, sizeof newsSum[0]);
      newsN++;
    }
    acc.remove(0, (de >= 0) ? de + 14 : te + 8);
  }
}

bool fetchNews() {
  newsTried = true;
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(8000);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  if (!http.begin(client, cfgNews)) return false;
  int code = http.GET();
  if (code != 200) { Serial.printf("News HTTP %d\n", code); http.end(); return false; }

  uint8_t keep = newsN;
  newsN = 0;
  PatientStream ps(http.getStream());
  String acc;
  acc.reserve(1500);
  char chunk[200];
  size_t total = 0;
  while (newsN < MAXNEWS && total < 120000) {
    size_t k = ps.readBytes(chunk, sizeof chunk - 1);
    if (!k) break;
    chunk[k] = 0;
    total += k;
    acc += chunk;
    newsFeedChunk(acc);
  }
  http.end();
  if (newsN == 0) { newsN = keep; Serial.println("News: no headlines found"); return false; }
  Serial.printf("News: %d headlines\n", newsN);
  return true;
}

bool fetchCalendar() {
  if (WiFi.status() != WL_CONNECTED || !cfgCal[0]) return false;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(10000);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);  // Google answers with a redirect first
  if (!http.begin(client, cfgCal)) return false;
  int code = http.GET();
  if (code != 200) { Serial.printf("Calendar HTTP %d\n", code); http.end(); return false; }
  String body = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, body)) { Serial.println("Calendar: could not read reply"); return false; }
  uint8_t cnt = 0;
  for (JsonObject e : doc.as<JsonArray>()) {
    if (cnt >= MAXRAW) break;
    int Y, M, D, h = 0, mi = 0;
    const char* sv = e["s"] | "";
    int got = sscanf(sv, "%d-%d-%dT%d:%d", &Y, &M, &D, &h, &mi);
    if (got < 3) continue;
    raw[cnt].day = daysFromCivil(Y, M, D);
    raw[cnt].min = (got >= 5 && !(e["a"] | 0)) ? (int16_t)(h * 60 + mi) : -1;
    char t[96];
    asciiClean(t, sizeof t, e["n"] | "(no title)");
    strlcpy(raw[cnt].title, t, sizeof raw[cnt].title);
    cnt++;
  }
  rawN = cnt;
  calFetched = true;
  Serial.printf("Calendar: %d upcoming events\n", rawN);
  return true;
}

// Builds the list the pill shows: your calendar items in date order, with any coming holiday slotted in
// by date; or, with no calendar, the news headlines. Returns 1 when what the pill is showing changed.
int rebuildPill() {
  if (cfgPill == 2) { uint8_t was = calN; calN = 0; calIdx = 0; return was ? 1 : 0; }   // strip hidden
  char oldT[64], oldW[16];
  if (calN) { strlcpy(oldT, cal[calIdx].title, sizeof oldT); strlcpy(oldW, cal[calIdx].when, sizeof oldW); }
  else { oldT[0] = 0; oldW[0] = 0; }
  uint8_t oldN = calN;

  tm n = nowTime();
  long today = daysFromCivil(n.tm_year + 1900, n.tm_mon + 1, n.tm_mday);
  int nowMin = n.tm_hour * 60 + n.tm_min;

  const int CAP = 16;
  CalItem items[CAP];
  long key[CAP];
  int cnt = 0;

  auto add = [&](uint8_t kind, const char* title, long day, int mn) {
    CalItem it;
    it.kind = kind;
    strlcpy(it.title, title, sizeof it.title);
    long d = day - today;
    char tm_[10] = "";
    if (mn >= 0) {
      int h = mn / 60, m = mn % 60;
      if (use24h) snprintf(tm_, sizeof tm_, "%02d:%02d", h, m);
      else snprintf(tm_, sizeof tm_, "%d:%02d%c", h % 12 ? h % 12 : 12, m, h < 12 ? 'a' : 'p');
    }
    int wd = (int)((day + 4) % 7);                        // 1970-01-01 was a Thursday
    int yy, mm, dd;
    civilFromDays(day, yy, mm, dd);
    if (d == 0)      { if (mn >= 0) snprintf(it.when, sizeof it.when, "Today %s", tm_); else snprintf(it.when, sizeof it.when, "Today"); }
    else if (d == 1) { if (mn >= 0) snprintf(it.when, sizeof it.when, "Tmrw %s", tm_);  else snprintf(it.when, sizeof it.when, "Tomorrow"); }
    else if (d < 7)  { if (mn >= 0) snprintf(it.when, sizeof it.when, "%.3s %s", DAYS[wd], tm_); else snprintf(it.when, sizeof it.when, "%.3s", DAYS[wd]); }
    else             { if (mn >= 0) snprintf(it.when, sizeof it.when, "%d/%d %s", mm, dd, tm_); else snprintf(it.when, sizeof it.when, "%.3s %d/%d", DAYS[wd], mm, dd); }
    if (cnt >= CAP) return;
    long k = day * 2000 + (mn < 0 ? 0 : mn + 1);
    int pos = cnt;
    while (pos > 0 && key[pos - 1] > k) { items[pos] = items[pos - 1]; key[pos] = key[pos - 1]; pos--; }
    items[pos] = it; key[pos] = k;
    cnt++;
  };

  bool calMode = calEnabled();
  if (calMode) {
    for (int i = 0; i < rawN; i++) {
      const RawEv &r = raw[i];
      if (r.day < today) continue;
      if (r.day == today && r.min >= 0 && r.min < nowMin) continue;     // timed event already started
      uint8_t kind = (strcasestr(r.title, "birthday") || strcasestr(r.title, "bday")) ? 1 : 0;
      add(kind, r.title, r.day, r.min);
    }
  }
  if (calMode && cnt > 0) {                                             // holidays coming up, by date
    int found = 0;
    time_t base = time(nullptr);
    for (int k = 1; k <= 21 && found < 2; k++) {
      time_t t = base + (time_t)k * 86400;
      tm f; localtime_r(&t, &f);
      const char* name = holidayFor(f);
      if (name) { add(2, name, today + k, -1); found++; }
    }
  }
  if (cnt == 0 && newsN > 0) {
    for (int i = 0; i < newsN && cnt < CAP; i++) {
      items[cnt].kind = 3;
      strlcpy(items[cnt].title, news[i], sizeof items[cnt].title);
      snprintf(items[cnt].when, sizeof items[cnt].when, "%d/%d", i + 1, newsN);
      cnt++;
    }
  }
  if (cnt == 0) {                                                       // nothing to show: say why
    const char* msg;
    if (calMode) msg = calFetched ? "Nothing coming up" : "Loading calendar...";
    else if (cfgNews[0]) msg = newsTried ? "News unavailable" : "Loading news...";
    else msg = "Add a calendar link or news feed";
    items[0].kind = 0; strlcpy(items[0].title, msg, sizeof items[0].title); items[0].when[0] = 0;
    cnt = 1;
  }

  calN = (cnt < MAXCAL) ? cnt : MAXCAL;
  for (int i = 0; i < calN; i++) cal[i] = items[i];
  if (calIdx >= calN) calIdx = 0;
  return (calN != oldN || strcmp(oldT, cal[calIdx].title) || strcmp(oldW, cal[calIdx].when)) ? 1 : 0;
}
#endif

// ---------------- news reader: tap a news headline on the clock -> headline + short summary, cycling ----------------
#if !DEMO_MODE
void redrawAll();                                           // defined further down
int newsShow = 0;                                           // which headline is on screen
uint32_t newsShownAt = 0, newsDwell = 10000;
const int NR_BTN_X = 8, NR_BTN_Y = 4, NR_BTN_W = 78, NR_BTN_H = 26;

// word-wraps text into a box; returns the y of the next line. Last line gets ".." if text didn't fit.
int newsWrap(const char* text, int x, int y, int maxW, int lineH, int maxLines) {
  String rest = text, line;
  int lines = 0;
  gfx.setTextDatum(L_BASELINE);
  while (rest.length() && lines < maxLines) {
    int sp = 0; line = "";
    for (;;) {
      int nx = rest.indexOf(' ', sp);
      String w = (nx < 0) ? rest.substring(sp) : rest.substring(sp, nx);
      String trial = line.length() ? line + " " + w : w;
      if (gfx.textWidth(trial) > maxW && line.length()) break;
      line = trial;
      if (nx < 0) { sp = rest.length(); break; }
      sp = nx + 1;
    }
    rest = rest.substring(sp);
    lines++;
    if (lines == maxLines && rest.length()) {               // out of room: end the last line with ..
      while (line.length() > 1 && gfx.textWidth(line + "..") > maxW) line.remove(line.length() - 1);
      line += "..";
    }
    gfx.drawString(line, x, y);
    y += lineH;
  }
  return y;
}

void newsBar() {                                            // thin bar along the bottom: how long until the next headline
  uint32_t el = millis() - newsShownAt;
  int w = (int)(304UL * (el > newsDwell ? newsDwell : el) / newsDwell);
  gfx.fillRect(8, 233, 304, 3, P.panel);
  if (w > 0) gfx.fillRect(8, 233, w, 3, P.accent);
}

void drawNews() {
  gfx.fillScreen(P.bg);
  gfx.fillRoundRect(NR_BTN_X, NR_BTN_Y, NR_BTN_W, NR_BTN_H, 8, P.panel);   // Back button
  gfx.fillTriangle(NR_BTN_X + 14, NR_BTN_Y + NR_BTN_H / 2, NR_BTN_X + 21, NR_BTN_Y + NR_BTN_H / 2 - 6, NR_BTN_X + 21, NR_BTN_Y + NR_BTN_H / 2 + 6, P.accent);
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Back", NR_BTN_X + 28, NR_BTN_Y + 18);
  char cnt[12];
  snprintf(cnt, sizeof cnt, "%d / %d", newsShow + 1, newsN);
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MR_DATUM);
  useSmall();
  gfx.drawString(cnt, 312, NR_BTN_Y + NR_BTN_H / 2);
  gfx.setTextDatum(MC_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString("NEWS", 200, NR_BTN_Y + NR_BTN_H / 2);

  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.text);
  int y = newsWrap(newsFull[newsShow], 10, 54, 300, 20, 4);
  if (newsSum[newsShow][0]) {
    y += 2;
    gfx.drawFastHLine(10, y - 10, 300, P.panel);
    useFree(&FreeSans9pt7b);
    gfx.setTextColor(P.muted);
    newsWrap(newsSum[newsShow], 10, y + 6, 300, 19, (228 - (y + 6)) / 19 + 1);
  }
  int len = strlen(newsFull[newsShow]) + strlen(newsSum[newsShow]);
  newsDwell = constrain(4000UL + (uint32_t)len * 55UL, 8000UL, 24000UL);   // about 18 characters a second, plus a pause
  newsShownAt = millis();
  newsBar();
}

void openNews(int idx) {
  if (newsN == 0) return;
  newsShow = constrain(idx, 0, newsN - 1);
  mode = MODE_NEWS;
  drawNews();
}

void newsReaderTick() {                                     // called from loop() while the reader is open
  static uint32_t lastBar = 0;
  uint32_t now = millis();
  if (now - newsShownAt >= newsDwell) {
    newsShow = (newsShow + 1) % newsN;
    drawNews();
    lastBar = now;
  } else if (now - lastBar >= 250) {
    lastBar = now;
    newsBar();
  }
}

void newsTouch(int x, int y) {
  if (y < NR_BTN_Y + NR_BTN_H + 8 && x < NR_BTN_X + NR_BTN_W + 10) {   // Back -> clock screen
    mode = MODE_MAIN;
    redrawAll();
    return;
  }
  newsShow = (newsShow + 1) % newsN;                        // a tap anywhere else skips to the next headline
  drawNews();
}
#endif

// ---------------- phone setup page (the clock makes its own WiFi; you join it from your phone) ----------------
#if !DEMO_MODE
WebServer web(80);
DNSServer dns;
char apPass[9];
String ssidOptions;
uint32_t setupRestartAt = 0;

const char* TZ_POSIX[] = {"EST5EDT,M3.2.0,M11.1.0", "CST6CDT,M3.2.0,M11.1.0", "MST7MDT,M3.2.0,M11.1.0", "MST7",
                          "PST8PDT,M3.2.0,M11.1.0", "AKST9AKDT,M3.2.0,M11.1.0", "HST10"};
const char* TZ_NAME[]  = {"Eastern", "Central", "Mountain", "Arizona (no daylight saving)", "Pacific", "Alaska", "Hawaii"};
const int TZ_N = 7;

String htmlEsc(const char* s) {
  String o;
  for (; *s; s++) {
    if (*s == '&') o += "&amp;";
    else if (*s == '<') o += "&lt;";
    else if (*s == '>') o += "&gt;";
    else if (*s == '"') o += "&quot;";
    else o += *s;
  }
  return o;
}

String setupPage() {
  String h;
  h.reserve(6000);
  h += R"HTML(<!doctype html><html><head><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>Clock setup</title><style>
body{margin:0;padding:20px;background:#0E1420;color:#F2F5FA;font:16px/1.45 system-ui,-apple-system,sans-serif}
h1{font-size:26px;margin:0 0 6px}h2{font-size:13px;letter-spacing:1.5px;text-transform:uppercase;color:#FFB454;margin:30px 0 4px}
p{color:#9AA7BD;font-size:14px;margin:4px 0}label{display:block;margin:14px 0 5px;color:#9AA7BD;font-size:14px}
input,select{width:100%;box-sizing:border-box;padding:13px;border-radius:10px;border:1px solid #2A3550;background:#1E2A42;color:#F2F5FA;font-size:16px}
.row{display:flex;gap:10px}.row>div{flex:1}.chk{display:flex;gap:10px;align-items:center}.chk input{width:auto}
button{width:100%;margin-top:30px;padding:15px;border:0;border-radius:12px;background:#FFB454;color:#0E1420;font-size:18px;font-weight:700}
</style></head><body><h1>Clock setup</h1>
<p>Change only what you want. Leave a password, key or link blank to keep what is already saved.</p>
<form method=post action=/save>
<h2>WiFi</h2><label>Network name</label><input name=ssid list=nets autocapitalize=none autocorrect=off value=")HTML";
  h += htmlEsc(cfgSsid);
  h += "\"><datalist id=nets>" + ssidOptions + R"HTML(</datalist>
<label>Password</label><input name=pass type=password autocapitalize=none placeholder=")HTML";
  h += cfgPass[0] ? "(saved) leave blank to keep" : "";
  h += R"HTML("><label class=chk><input type=checkbox name=nopass value=1> This network has no password</label>
<h2>Weather and time</h2><label>City or ZIP code</label><input name=loc autocapitalize=none value=")HTML";
  h += htmlEsc(cfgLoc);
  h += R"HTML(" placeholder="e.g. Denver or 80202">
<div class=row><div><label>Country code</label><input name=cc maxlength=2 value=")HTML";
  h += htmlEsc(cfgCC);
  h += R"HTML("></div><div><label>Temperature</label><select name=u><option value=F)HTML";
  h += cfgF ? " selected" : "";
  h += ">Fahrenheit</option><option value=C";
  h += cfgF ? "" : " selected";
  h += R"HTML(>Celsius</option></select></div></div>
<label>Time zone</label><select name=tz>)HTML";
  int cur = TZ_N;
  for (int i = 0; i < TZ_N; i++) if (!strcmp(cfgTz, TZ_POSIX[i])) cur = i;
  for (int i = 0; i < TZ_N; i++) {
    h += "<option value=" + String(i) + (i == cur ? " selected" : "") + ">" + TZ_NAME[i] + "</option>";
  }
  h += "<option value=" + String(TZ_N) + (cur == TZ_N ? " selected" : "") + ">Other (type below)</option></select>";
  h += R"HTML(<label>Other time zone (advanced)</label><input name=tzc autocapitalize=none value=")HTML";
  h += cur == TZ_N ? htmlEsc(cfgTz) : String("");
  h += R"HTML(" placeholder="e.g. GMT0BST,M3.5.0/1,M10.5.0">
<h2>Strip under the clock</h2><label>Show</label><select name=pill><option value=0)HTML";
  h += cfgPill == 0 ? " selected" : "";
  h += ">Calendar (news if there is no calendar link)</option><option value=1";
  h += cfgPill == 1 ? " selected" : "";
  h += R"HTML(>News headlines only</option><option value=2)HTML";
  h += cfgPill == 2 ? " selected" : "";
  h += R"HTML(>Hide the strip</option></select>
<label>Google Calendar link</label><input name=cal autocapitalize=none placeholder=")HTML";
  h += cfgCal[0] ? "(saved) blank = keep, - = remove" : "https://script.google.com/macros/s/.../exec";
  h += R"HTML("><label>News feed (RSS link)</label><input name=news type=url autocapitalize=none value=")HTML";
  h += htmlEsc(cfgNews);
  h += R"HTML("><p>Links must start with https://</p>
<h2>Tiles</h2><p>Each of the six tiles can show sports scores, a stock, sun and moon, air quality or a world clock. Only the choices that match what a tile shows are used. You can also change these on the clock under Settings, Customize layout.</p>)HTML";
  for (int t = 0; t < 6; t++) {
    String n = String(t);
    h += "<h3>Row " + String(t / 3 + 1) + " - Tile " + String(t % 3 + 1) + "</h3><label>Shows</label><select name=ty" + n + ">";
    for (int k = 0; k < TT_N; k++) h += "<option value=" + String(k) + (cfgType[t] == k ? " selected" : "") + ">" + TYPE_LBL[k] + "</option>";
    h += "</select>";
    int hi = (cfgSlot[t] > 0 && cfgSlot[t] <= ALT_N) ? cfgSlot[t] - 1 : 6 + (t % 3);
    h += "<label>Sports league</label><select name=slot" + n + ">";
    for (int a = 0; a < ALT_N; a++) h += "<option value=" + String(a + 1) + (hi == a ? " selected" : "") + ">" + ALTS[a].name + "</option>";
    h += "</select><label>Sports when off-season</label><select name=alt" + n + "><option value=0" + (cfgAlt[t] == 0 ? " selected" : "") + ">Count down to the season</option>";
    for (int a = 0; a < ALT_N; a++) h += "<option value=" + String(a + 1) + (cfgAlt[t] == a + 1 ? " selected" : "") + ">Show " + ALTS[a].name + "</option>";
    h += "</select><label>Stock ticker</label><input name=tk" + n + " maxlength=5 autocapitalize=characters value=\"";
    char kk[4]; snprintf(kk, sizeof kk, "s%d", t);
    h += htmlEsc(prefs.getString(kk, DEF_TICK[t]).c_str());
    h += "\"><label>World clock city</label><select name=wc" + n + ">";
    for (int c = 0; c < WORLD_N; c++) h += "<option value=" + String(c) + (cfgCity[t] == c ? " selected" : "") + ">" + WORLD[c].name + "</option>";
    h += "</select>";
  }
  h += R"HTML(<h2>Stocks</h2><label>Finnhub key (free at finnhub.io)</label><input name=key autocapitalize=none placeholder=")HTML";
  h += cfgKey[0] ? "(saved) blank = keep, - = remove" : "paste your key";
  h += R"HTML("><h2>Start over</h2><label class=chk><input type=checkbox name=reset value=1> Erase everything saved on the clock</label>
<button type=submit>Save and restart</button></form>
<h2>Update the clock's software</h2><p>The clock can also update itself: tap the gear, then Update. This box is only for a software file you were sent (it ends in .bin). Choose it, tap Update, and keep this page open for about a minute. Your settings are kept.</p>
<form id=upf><input type=file id=fw accept=".bin"><p id=ups></p><button type=submit>Update software</button></form>
<script>
var fw=document.getElementById('fw'),ups=document.getElementById('ups');
fw.onchange=function(){var f=fw.files[0];ups.textContent=f?('Chosen: '+f.name+' ('+Math.round(f.size/1024)+' KB)'):''};
document.getElementById('upf').onsubmit=function(e){e.preventDefault();var f=fw.files[0];
if(!f){ups.textContent='Choose the .bin file first.';return}
var fd=new FormData();fd.append('fw',f,f.name);var x=new XMLHttpRequest();x.open('POST','/update');
x.upload.onprogress=function(ev){if(ev.lengthComputable)ups.textContent='Sending '+Math.round(ev.loaded*100/ev.total)+'% - keep this page open'};
x.onload=function(){document.open();document.write(x.responseText);document.close()};
x.onerror=function(){ups.textContent='The file could not be sent (the phone could not read it, or the connection dropped). Try again.'};
x.send(fd)};
</script>
<p>This clock's software was built )HTML";
  h += __DATE__;
  h += " ";
  h += __TIME__;
  h += "</p></body></html>";
  return h;
}

void handleRoot() { web.send(200, "text/html", setupPage()); }

// keep a secret/link when the box is blank, remove it when "-" is typed
void saveSecret(const char* arg, const char* key) {
  String v = web.arg(arg);
  v.trim();
  if (v == "-") prefs.putString(key, "");
  else if (v.length()) prefs.putString(key, v);
}

void handleSave() {
  if (web.arg("reset") == "1") {
    prefs.clear();
  } else {
    String v = web.arg("ssid"); v.trim();
    if (v.length()) prefs.putString("ssid", v);
    if (web.arg("nopass") == "1") prefs.putString("pass", "");
    else if (web.arg("pass").length()) prefs.putString("pass", web.arg("pass"));

    v = web.arg("loc"); v.trim();
    prefs.putString("loc", v);
    v = web.arg("cc"); v.trim(); v.toUpperCase();
    prefs.putString("cc", v);
    prefs.putBool("f", web.arg("u") != "C");
    int tzi = web.arg("tz").toInt();
    if (tzi >= 0 && tzi < TZ_N) prefs.putString("tz", TZ_POSIX[tzi]);
    else { v = web.arg("tzc"); v.trim(); if (v.length()) prefs.putString("tz", v); }

    int pl = web.arg("pill").toInt();
    prefs.putUChar("pill", (pl >= 0 && pl <= 2) ? pl : 0);
    v = web.arg("news"); v.trim();
    prefs.putString("news", v);
    auto argOf = [](const char* prefix, int t) {            // form field "<prefix><tile>"
      char nm[10];
      snprintf(nm, sizeof nm, "%s%d", prefix, t);
      return web.arg(nm);
    };
    for (int t = 0; t < 6; t++) {
      char key[8];
      int a;
      snprintf(key, sizeof key, "ty%d", t);
      a = argOf("ty", t).toInt();
      prefs.putUChar(key, (uint8_t)((a >= 0 && a < TT_N) ? a : 0));
      snprintf(key, sizeof key, "alt%d", t);
      a = argOf("alt", t).toInt();
      prefs.putUChar(key, (uint8_t)((a >= 0 && a <= ALT_N) ? a : 0));
      snprintf(key, sizeof key, "slot%d", t);
      a = argOf("slot", t).toInt();
      prefs.putUChar(key, (uint8_t)((a >= 0 && a <= ALT_N) ? a : 0));
      snprintf(key, sizeof key, "wc%d", t);
      a = argOf("wc", t).toInt();
      prefs.putUChar(key, (uint8_t)((a >= 0 && a < WORLD_N) ? a : 0));
      String tk = argOf("tk", t);
      tk.trim(); tk.toUpperCase();
      if (tk.length()) { snprintf(key, sizeof key, "s%d", t); prefs.putString(key, tk); }
    }
    saveSecret("cal", "cal");
    { String c = web.arg("cal"); c.trim();                   // a new calendar link switches the strip from news to the calendar
      if (c.length() && c != "-" && cfgPill == 1 && web.arg("pill").toInt() == 1) prefs.putUChar("pill", 0); }
    saveSecret("key", "key");
  }
  web.send(200, "text/html",
    "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<body style='background:#0E1420;color:#F2F5FA;font:20px system-ui;padding:40px;text-align:center'>"
    "<h1>Saved</h1><p style='color:#9AA7BD'>The clock is restarting. You can close this page and reconnect your phone to your normal WiFi.</p>");
  setupRestartAt = millis() + 1500;
  if (setupRestartAt == 0) setupRestartAt = 1;
}

void drawSetup();
// ---- software update from the phone: the file is checked by the update code, and nothing changes unless it is good ----
bool updateOk = false;
String updateMsg;
size_t updWritten = 0, updTotal = 0;
int updBarPct = -1;

void drawUpdateBar(int pct) {
  if (pct == updBarPct) return;
  updBarPct = pct;
  gfx.drawRoundRect(40, 160, 240, 14, 5, P.muted);
  gfx.fillRoundRect(42, 162, (236 * pct) / 100, 10, 3, P.accent);
}

void handleUpdateUpload() {
  HTTPUpload &up = web.upload();
  if (up.status == UPLOAD_FILE_START) {
    updateOk = false;
    updateMsg = "";
    updWritten = 0;
    updBarPct = -1;
    updTotal = (size_t)web.clientContentLength();         // a little more than the file itself
    Serial.printf("Update: receiving %s, about %u bytes\n", up.filename.c_str(), (unsigned)updTotal);
    gfx.fillScreen(P.bg);
    useFree(&FreeSansBold12pt7b);
    gfx.setTextColor(P.text);
    gfx.setTextDatum(MC_DATUM);
    gfx.drawString("Updating software...", 160, 100);
    useSmall();
    gfx.setTextColor(P.muted);
    gfx.drawString("Please don't unplug the clock", 160, 135);
    gfx.drawString("Preparing...", 160, 192);
    if (!Update.begin(updTotal ? updTotal : UPDATE_SIZE_UNKNOWN)) {
      updateMsg = Update.errorString();
      Serial.printf("Update: could not start (%s)\n", updateMsg.c_str());
    } else {
      gfx.fillRect(0, 184, 320, 16, P.bg);
      drawUpdateBar(0);
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (!updateMsg.length()) {
      if (Update.write(up.buf, up.currentSize) != up.currentSize) {
        updateMsg = Update.errorString();
        Serial.printf("Update: write failed (%s)\n", updateMsg.c_str());
      } else {
        updWritten += up.currentSize;
        if (updTotal) { size_t pc = (updWritten * 100) / updTotal; drawUpdateBar(pc > 100 ? 100 : (int)pc); }
      }
    }
  } else if (up.status == UPLOAD_FILE_END) {
    Serial.printf("Update: received %u bytes\n", (unsigned)updWritten);
    if (updateMsg.length()) Update.abort();
    else if (Update.end(true)) { updateOk = true; drawUpdateBar(100); Serial.println("Update: finished, restarting soon"); }
    else { updateMsg = Update.errorString(); Serial.printf("Update: could not finish (%s)\n", updateMsg.c_str()); }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    updateMsg = "The upload was interrupted";
    Serial.println("Update: upload interrupted");
  }
}

void handleUpdateDone() {
  const char* head = "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
                     "<body style='background:#0E1420;color:#F2F5FA;font:20px system-ui;padding:40px;text-align:center'>";
  if (updateOk) {
    web.send(200, "text/html", String(head) + "<h1>Updated</h1><p style='color:#9AA7BD'>The clock is restarting with the new software. You can close this page.</p>");
    setupRestartAt = millis() + 2000;
    if (setupRestartAt == 0) setupRestartAt = 1;
  } else {
    web.send(500, "text/html", String(head) + "<h1>Update failed</h1><p style='color:#9AA7BD'>" + htmlEsc(updateMsg.length() ? updateMsg.c_str() : "No file received") +
             ".</p><p style='color:#9AA7BD'>Nothing on the clock was changed. Go back and try again, making sure the file is the one you were sent.</p>");
    drawSetup();                                          // put the setup screen back
  }
}

void handleNotFound() {                                   // phones probe odd addresses; send them all to the setup page
  web.sendHeader("Location", "http://192.168.4.1/", true);
  web.send(302, "text/plain", "");
}

void drawSetupCard(int y, int h, int num, const char* l1, const char* l2, const char* l3) {
  gfx.fillRoundRect(8, y, 304, h, 10, P.panel);
  gfx.fillCircle(28, y + h / 2, 11, P.accent);
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.bg);
  gfx.setTextDatum(C_BASELINE);
  char nb[2] = {(char)('0' + num), 0};
  gfx.drawString(nb, 28, y + h / 2 + 6);

  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(ML_DATUM);
  gfx.drawString(l1, 50, y + 12);
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(l2, 50, y + 34);
  if (l3) {
    useSmall();
    gfx.setTextColor(P.accent);
    gfx.setTextDatum(ML_DATUM);
    gfx.drawString(l3, 50, y + 51);
  }
}

void drawSetup() {
  gfx.fillScreen(P.bg);
  gfx.fillTriangle(12, 18, 20, 10, 20, 26, P.muted);          // back arrow
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Setup from your phone", 32, 27);
  char pw[24];
  snprintf(pw, sizeof pw, "Password: %s", apPass);
  drawSetupCard(36, 64, 1, "On your phone, join the WiFi network", "theBox", pw);
  drawSetupCard(104, 48, 2, "A setup page opens. If not, type", "http://192.168.4.1", nullptr);
  drawSetupCard(156, 48, 3, "Enter your WiFi, location and keys", "Tap Save to finish", nullptr);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Won't open? Turn off mobile data and retry", 160, 214);
  gfx.drawString("Back arrow cancels", 160, 229);
}

void startSetup() {
  setPalette(false);
  mode = MODE_SETUP;
  gfx.fillScreen(P.bg);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Starting setup...", 160, 120);

  WiFi.mode(WIFI_STA);                                    // look for nearby networks to offer in the list
  WiFi.disconnect();
  delay(100);
  int n = WiFi.scanNetworks();
  ssidOptions = "";
  for (int i = 0; i < n && i < 15; i++) {
    String name = WiFi.SSID(i);
    if (name.length()) ssidOptions += "<option value=\"" + htmlEsc(name.c_str()) + "\">";
  }
  WiFi.scanDelete();

  snprintf(apPass, sizeof apPass, "%08lu", (unsigned long)(esp_random() % 100000000UL));
  WiFi.mode(WIFI_AP);
  WiFi.softAP("theBox", apPass);
  delay(300);
  dns.start(53, "*", WiFi.softAPIP());
  web.on("/", HTTP_GET, handleRoot);
  web.on("/save", HTTP_POST, handleSave);
  web.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  web.onNotFound(handleNotFound);
  web.begin();
  setupRestartAt = 0;
  drawSetup();
  Serial.printf("Setup page: join theBox, password %s, open 192.168.4.1\n", apPass);
}

void setupTouch(int x, int y) {
  if (y < 34 && x < 120) ESP.restart();                   // back arrow: leave setup (restart is the cleanest way out)
}
#endif

// ---------------- US holidays, worked out locally ----------------
// Names are kept to ~12 characters so they fit beside the date.
// Weekday numbers: 0 = Sunday ... 6 = Saturday.
const char* holidayFor(const tm &n) {
  int year = n.tm_year + 1900;
  int m = n.tm_mon + 1, d = n.tm_mday, w = n.tm_wday;
  int nth = (d - 1) / 7 + 1;                 // 1st, 2nd, 3rd... occurrence of this weekday this month

  // fixed dates
  if (m == 1  && d == 1)  return "New Year's";
  if (m == 2  && d == 14) return "Valentine's";
  if (m == 6  && d == 19) return "Juneteenth";
  if (m == 7  && d == 4)  return "Independence";
  if (m == 10 && d == 31) return "Halloween";
  if (m == 11 && d == 11) return "Veterans Day";
  if (m == 12 && d == 24) return "Xmas Eve";
  if (m == 12 && d == 25) return "Christmas";
  if (m == 12 && d == 31) return "NYE";

  // "nth weekday of the month"
  if (m == 1  && w == 1 && nth == 3) return "MLK Day";
  if (m == 2  && w == 1 && nth == 3) return "Presidents";
  if (m == 5  && w == 0 && nth == 2) return "Mother's Day";
  if (m == 5  && w == 1 && d + 7 > 31) return "Memorial Day";   // last Monday of May
  if (m == 6  && w == 0 && nth == 3) return "Father's Day";
  if (m == 9  && w == 1 && nth == 1) return "Labor Day";
  if (m == 10 && w == 1 && nth == 2) return "Columbus Day";
  if (m == 11 && w == 4 && nth == 4) return "Thanksgiving";

  // Easter (standard Gregorian calculation)
  int a = year % 19, b = year / 100, c = year % 100;
  int dd = b / 4, e = b % 4, f = (b + 8) / 25, g = (b - f + 1) / 3;
  int h = (19 * a + b - dd - g + 15) % 30;
  int i = c / 4, k = c % 4;
  int l = (32 + 2 * e + 2 * i - h - k) % 7;
  int mm = (a + 11 * h + 22 * l) / 451;
  int easterMonth = (h + l - 7 * mm + 114) / 31;
  int easterDay = ((h + l - 7 * mm + 114) % 31) + 1;
  if (m == easterMonth && d == easterDay) return "Easter";

  return nullptr;
}

// ---------------- small icons ----------------
void drawCalIcon(uint8_t kind, int cx, int cy, uint16_t c) {
  if (kind == 0) {                       // calendar
    gfx.drawRoundRect(cx - 5, cy - 4, 11, 10, 2, c);
    gfx.drawFastHLine(cx - 5, cy - 1, 11, c);
    gfx.drawFastVLine(cx - 2, cy - 6, 3, c);
    gfx.drawFastVLine(cx + 2, cy - 6, 3, c);
  } else if (kind == 1) {                // gift
    gfx.drawRect(cx - 5, cy, 11, 6, c);
    gfx.drawRect(cx - 6, cy - 3, 13, 3, c);
    gfx.drawFastVLine(cx, cy - 3, 9, c);
    gfx.drawLine(cx, cy - 3, cx - 3, cy - 6, c);
    gfx.drawLine(cx, cy - 3, cx + 3, cy - 6, c);
  } else if (kind == 2) {                // sparkle (holiday)
    gfx.fillTriangle(cx, cy - 6, cx - 2, cy, cx + 2, cy, c);
    gfx.fillTriangle(cx, cy + 6, cx - 2, cy, cx + 2, cy, c);
    gfx.fillTriangle(cx - 6, cy, cx, cy - 2, cx, cy + 2, c);
    gfx.fillTriangle(cx + 6, cy, cx, cy - 2, cx, cy + 2, c);
  } else {                               // newspaper (news headline)
    gfx.drawRoundRect(cx - 5, cy - 5, 11, 11, 2, c);
    gfx.drawFastHLine(cx - 3, cy - 2, 7, c);
    gfx.drawFastHLine(cx - 3, cy, 7, c);
    gfx.drawFastHLine(cx - 3, cy + 2, 4, c);
  }
}

void drawGear(int cx, int cy, uint16_t c) {
  gfx.drawCircle(cx, cy, 2, c);
  gfx.drawCircle(cx, cy, 5, c);
  for (int a = 0; a < 8; a++) {
    float rad = a * 0.785398f;
    gfx.drawLine(cx + (int)(cosf(rad) * 5), cy + (int)(sinf(rad) * 5),
                 cx + (int)(cosf(rad) * 7), cy + (int)(sinf(rad) * 7), c);
  }
}

// ---------------- drawing: clock column ----------------
void drawClock() {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  tm n = nowTime();
  gfx.fillRect(PAD, ROW1_Y - 6, LEFT_W, 72, P.bg);          // starts a little above the row: the tops of the date letters reach up past it
  if (!timeValid()) {
    useFree(&FreeSans9pt7b);
    gfx.setTextColor(P.muted);
    gfx.setTextDatum(BL_DATUM);
    gfx.drawString("Getting the time...", PAD, 22);
    return;
  }

  char buf[32];
  holiday = holidayFor(n);
  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(L_BASELINE);
  if (holiday) {
    // holiday today: short date, then sparkle + holiday name in the accent color
    snprintf(buf, sizeof buf, "%.3s, %.3s %d", DAYS[n.tm_wday], MONTHS[n.tm_mon], n.tm_mday);
    gfx.drawString(buf, PAD, 22);
    int ix = PAD + gfx.textWidth(buf) + 12;
    drawCalIcon(2, ix + 5, 17, P.accent);
    useSmall();
    gfx.setTextColor(P.accent);
    gfx.setTextDatum(BL_DATUM);
    gfx.drawString(fitText(holiday, PAD + LEFT_W - (ix + 14)), ix + 14, 22);
  } else {
    snprintf(buf, sizeof buf, "%.3s, %s %d", DAYS[n.tm_wday], MONTHS[n.tm_mon], n.tm_mday);
    gfx.drawString(buf, PAD, 22);
  }

  int h = use24h ? n.tm_hour : (n.tm_hour % 12 == 0 ? 12 : n.tm_hour % 12);
  snprintf(buf, sizeof buf, use24h ? "%02d:%02d" : "%d:%02d", h, n.tm_min);
  useFree(&FreeSansBold24pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(buf, PAD, 68);
  int tw = gfx.textWidth(buf);

  if (!use24h) {
    useFree(&FreeSansBold9pt7b);
    gfx.setTextColor(P.accent);
    gfx.drawString(n.tm_hour >= 12 ? "PM" : "AM", PAD + tw + 6, 68);
  }

}

// ---------------- drawing: calendar / news pill ----------------
// Long titles scroll sideways inside the pill (drawn in a small off-screen strip so it doesn't flicker).
TFT_eSprite pillSpr = TFT_eSprite(&tft);
bool pillSprOk = false, pillScroll = false;
int pillX = 0, pillMaxW = 0, pillTextW = 0, pillOff = 0;
uint32_t pillWait = 0, pillLast = 0, pillShown = 0;

const char* pillTitle() { return calN ? cal[calIdx].title : "Loading..."; }

void drawPillText() {
  const char* t = pillTitle();
  if (!pillSprOk) {                                       // fallback if the strip can't be created
    gfx.fillRect(pillX, PILL_Y + 2, pillMaxW, 12, P.panel);
    useSmall();
    gfx.setTextDatum(ML_DATUM);
    gfx.setTextColor(P.text);
    gfx.drawString(fitText(t, pillMaxW), pillX, PILL_Y + 8);
    return;
  }
  pillSpr.fillSprite(P.panel);
  pillSpr.setTextDatum(ML_DATUM);
  pillSpr.setTextColor(P.text, P.panel);
  pillSpr.drawString(t, -pillOff, 6);
  gfx.pushSpr(pillSpr, pillX, PILL_Y + 2);
}

void drawPill() {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  int x = PAD, y = PILL_Y, w = LEFT_W;
  if (cfgPill == 2) {                                     // strip hidden in Customize layout
    gfx.fillRect(x, y, w, PILL_H, P.bg);
    if (pillSprOk) { pillSpr.deleteSprite(); pillSprOk = false; }
    pillScroll = false;
    return;
  }
  uint8_t kind = calN ? cal[calIdx].kind : 0;
  const char* when = calN ? cal[calIdx].when : "";
  gfx.fillRoundRect(x, y, w, PILL_H, 8, P.panel);
  drawCalIcon(kind, x + 13, y + 8, (kind == 1) ? P.pink : P.accent);

  useSmall();
  gfx.setTextDatum(MR_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString(when, x + w - 9, y + 8);
  int rw = gfx.textWidth(when);

  pillX = x + 25;
  pillMaxW = w - 9 - rw - (rw ? 6 : 0) - 25;
  pillOff = 0;
  if (pillSprOk) { pillSpr.deleteSprite(); pillSprOk = false; }
  pillSprOk = (pillSpr.createSprite(pillMaxW, 12) != nullptr);
  pillScroll = false;
  if (pillSprOk) {
    pillSpr.setFreeFont(NULL);
    pillSpr.setTextFont(1);
    pillSpr.setTextSize(1);
    pillTextW = pillSpr.textWidth(pillTitle());
    pillScroll = pillTextW > pillMaxW;
  }
  pillShown = millis();
  pillWait = pillShown + 1800;                            // rest a moment before scrolling
  drawPillText();
}

void tickPill() {                                         // called from loop()
  if (sleepMode) return;                                  // sleep mode draws its own screen
  uint32_t now = millis();
  if (!pillScroll) {
#if !DEMO_MODE
    if (calN > 1 && cal[calIdx].kind == 3 && now - pillShown > 9000) {   // news: next headline
      calIdx = (calIdx + 1) % calN;
      drawPill();
    }
#endif
    return;
  }
  if (now < pillWait || now - pillLast < 35) return;
  pillLast = now;
  pillOff += 1;
  if (pillOff > pillTextW - pillMaxW + 20) {              // reached the end
#if !DEMO_MODE
    if (calN > 1 && cal[calIdx].kind == 3) {              // news: move on to the next headline
      calIdx = (calIdx + 1) % calN;
      drawPill();
      return;
    }
#endif
    pillOff = 0;                                          // otherwise pause, then scroll again
    pillWait = now + 2500;
  }
  drawPillText();
}

// ---------------- drawing: weather card ----------------
void drawCloud(int cx, int cy, uint16_t c) {
  gfx.fillCircle(cx - 7, cy + 3, 5, c);
  gfx.fillCircle(cx + 1, cy, 7, c);
  gfx.fillCircle(cx + 9, cy + 3, 5, c);
  gfx.fillRect(cx - 7, cy + 3, 17, 6, c);
}

void drawSun(int cx, int cy, int r, uint16_t c) {
  gfx.fillCircle(cx, cy, r, c);
  for (int a = 0; a < 8; a++) {
    float rad = a * 0.785398f;
    int x1 = cx + (int)(cosf(rad) * (r + 3));
    int y1 = cy + (int)(sinf(rad) * (r + 3));
    int x2 = cx + (int)(cosf(rad) * (r + 6));
    int y2 = cy + (int)(sinf(rad) * (r + 6));
    gfx.drawLine(x1, y1, x2, y2, c);
  }
}

void drawMoon(int cx, int cy, int r, uint16_t c) {        // crescent: a disc with a bite taken out
  gfx.fillCircle(cx, cy, r, c);
  gfx.fillCircle(cx + r / 2 + 1, cy - r / 3, r - 1, P.panel);
}

void drawWeatherIcon(int cx, int cy, uint8_t cond, bool night) {
  switch (cond) {
    case 0:
      if (night) {
        drawMoon(cx - 2, cy, 8, P.text);
        gfx.fillCircle(cx + 9, cy - 8, 1, P.text);
        gfx.fillCircle(cx + 12, cy + 1, 1, P.text);
      } else drawSun(cx, cy, 7, P.accent);
      break;
    case 1:
      if (night) drawMoon(cx - 6, cy - 6, 6, P.text);
      else drawSun(cx - 6, cy - 6, 5, P.accent);
      drawCloud(cx + 1, cy + 3, P.cloud);
      break;
    case 2: drawCloud(cx, cy, P.cloud); break;
    case 3:
      drawCloud(cx, cy - 4, P.cloud);
      for (int i = -1; i <= 1; i++) gfx.drawLine(cx + i * 7, cy + 7, cx + i * 7 - 2, cy + 12, P.rain);
      break;
    case 4:
      drawCloud(cx, cy - 4, P.cloud);
      for (int i = -1; i <= 1; i++) gfx.fillCircle(cx + i * 7, cy + 10, 1, P.text);
      break;
    default:
      drawCloud(cx, cy - 4, P.cloud);
      gfx.fillTriangle(cx + 2, cy + 3, cx - 3, cy + 10, cx + 1, cy + 10, P.accent);
      gfx.fillTriangle(cx + 1, cy + 8, cx + 5, cy + 8, cx - 1, cy + 15, P.accent);
      break;
  }
}

void drawWeather() {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  gfx.fillRoundRect(WX, ROW1_Y, WW, ROW1_H, 10, P.panel);
#if DEMO_MODE
  bool night = !isDay;                                     // demo: follow the day/night look
#else
  bool night = wxNight;
#endif
  drawWeatherIcon(WX + 28, ROW1_Y + 36, wx.cond, night);

  char buf[8];
  snprintf(buf, sizeof buf, "%d", wx.temp);
  useFree(strlen(buf) < 3 ? &FreeSansBold18pt7b : &FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(R_BASELINE);
  gfx.drawString(buf, WX + WW - 16, ROW1_Y + 48);
  gfx.drawCircle(WX + WW - 11, ROW1_Y + 26, 2, P.text);   // degree sign

#if DEMO_MODE
  String place = "Denver";
#else
  String place = cfgPlace[0] ? String(cfgPlace) : String(cfgLoc[0] ? cfgLoc : "Set ZIP");   // no ZIP saved: say so (tap the card to set it)
#endif
  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString(fitText(place, WW - 20), WX + 10, ROW1_Y + 10);   // the place, left-aligned like the tile titles

  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.text);
  gfx.drawString((night && wx.cond == 0) ? "Clear" : WX_TEXT[wx.cond], WX + 10, ROW1_Y + 60);
  snprintf(buf, sizeof buf, "H %d", wx.hi);
  gfx.setTextColor(P.muted);
  gfx.drawString(buf, WX + 10, ROW1_Y + 74);
  snprintf(buf, sizeof buf, "L %d", wx.lo);
  gfx.drawString(buf, WX + 52, ROW1_Y + 74);

  drawGear(WX + WW - 14, ROW1_Y + 74, P.muted);            // settings gear
  xmasSnowCap(6);                                           // Christmas Day: snow on top of the card
}

// ---------------- drawing: stock tiles ----------------
void drawSpark(int x, int y, int w, int h, const float *v, int n, uint16_t col) {
  float mn = v[0], mx = v[0];
  for (int i = 1; i < n; i++) { if (v[i] < mn) mn = v[i]; if (v[i] > mx) mx = v[i]; }
  float rng = (mx - mn) < 0.001f ? 1.0f : (mx - mn);
  int px = x, py = y + h - (int)((v[0] - mn) / rng * h);
  for (int i = 1; i < n; i++) {
    int cx = x + i * (w - 1) / (n - 1);
    int cy = y + h - (int)((v[i] - mn) / rng * h);
    gfx.drawLine(px, py, cx, cy, col);
    gfx.drawLine(px, py + 1, cx, cy + 1, col);
    px = cx; py = cy;
  }
}

// ---------------- tile geometry: slots 0-2 are row 1, slots 3-5 are row 2 ----------------
void tileGeom(int i, int* x, int* y, int* h) {
  *x = TILE_X0 + (i % 3) * (TILE_W + TILE_GAP);
  *y = (i < 3) ? ROW2_Y : ROW3_Y;
  *h = (i < 3) ? ROW2_H : ROW3_H;
}

// ---------------- sun & moon (worked out on the device: no key, no internet) ----------------
long dayNum(int y, int m, int d) {                         // days since 1970-01-01
  y -= (m <= 2);
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + doe - 719468L;
}

// minutes after local midnight; -1 when the sun does not rise / set that day (polar regions)
void sunTimes(long days, float lat, float lon, int offMin, int* rise, int* set) {
  const double D2R = 3.14159265358979 / 180.0;
  *rise = -1; *set = -1;
  double n  = (double)days + 2440588.0 - 2451545.0 + 0.0008;
  double Js = n - lon / 360.0;
  double M  = fmod(357.5291 + 0.98560028 * Js, 360.0); if (M < 0) M += 360.0;
  double C  = 1.9148 * sin(M * D2R) + 0.02 * sin(2 * M * D2R) + 0.0003 * sin(3 * M * D2R);
  double lam = fmod(M + C + 180.0 + 102.9372, 360.0) * D2R;
  double Jt = 2451545.0 + Js + 0.0053 * sin(M * D2R) - 0.0069 * sin(2 * lam);
  double sd = sin(lam) * sin(23.4397 * D2R);
  double cd = cos(asin(sd));
  double cw = (sin(-0.833 * D2R) - sin(lat * D2R) * sd) / (cos(lat * D2R) * cd);
  if (cw > 1.0 || cw < -1.0) return;
  double w = acos(cw) / D2R;
  double jr = Jt - w / 360.0, jsn = Jt + w / 360.0;
  double fr = fmod(jr - 2440587.5, 1.0), fs = fmod(jsn - 2440587.5, 1.0);
  if (fr < 0) fr += 1.0;
  if (fs < 0) fs += 1.0;
  *rise = ((int)lround(fr * 1440.0) + offMin + 2880) % 1440;
  *set  = ((int)lround(fs * 1440.0) + offMin + 2880) % 1440;
}

// moon: lit percentage and phase 0 new, 1 waxing crescent, 2 first quarter, 3 waxing gibbous, 4 full, 5-7 waning
void moonInfo(long days, int* pct, int* phase) {
  const double SYN = 29.530588853;
  double age = fmod((double)days + 2440588.0 - 2451550.1, SYN);
  if (age < 0) age += SYN;
  *pct = (int)lround((1.0 - cos(2.0 * 3.14159265358979 * age / SYN)) * 50.0);
  *phase = ((int)(age / SYN * 8.0 + 0.5)) % 8;
}

int utcOffsetMin() {                                       // current offset of your time zone, daylight saving included
#if DEMO_MODE
  return -360;
#else
  time_t t = time(nullptr);
  tm lt, gt;
  localtime_r(&t, &lt);
  gmtime_r(&t, &gt);
  int dd = lt.tm_yday - gt.tm_yday;
  if (dd < -1) dd = 1; else if (dd > 1) dd = -1;           // year boundary
  return dd * 1440 + (lt.tm_hour * 60 + lt.tm_min) - (gt.tm_hour * 60 + gt.tm_min);
#endif
}

void fmtMinutes(int m, char* out, size_t n) {              // "7:05a" or "07:05"
  if (m < 0) { snprintf(out, n, "--"); return; }
  int h = m / 60, mi = m % 60;
  if (use24h) snprintf(out, n, "%02d:%02d", h, mi);
  else snprintf(out, n, "%d:%02d%c", h % 12 == 0 ? 12 : h % 12, mi, h < 12 ? 'a' : 'p');
}

void drawSun(int i) {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  int x, y, h;
  tileGeom(i, &x, &y, &h);
  gfx.fillRoundRect(x, y, TILE_W, h, 8, P.panel);
  bool tall = h > 58;                                      // bottom row (61 high) keeps its spacing; the 56-high top row is packed tighter
  int b1 = 30, b2 = tall ? 47 : 49;                        // baselines of the RISE and SET times
  tm n = nowTime();
  long days = dayNum(n.tm_year + 1900, n.tm_mon + 1, n.tm_mday);
#if DEMO_MODE
  float lat = WX_LAT, lon = WX_LON;
#else
  float lat = cfgLat, lon = cfgLon;
#endif
  int rise, set, pct, phase;
  sunTimes(days, lat, lon, utcOffsetMin(), &rise, &set);
  moonInfo(days, &pct, &phase);

  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString("SUN & MOON", x + 7, y + 9);

  char buf[10];
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(R_BASELINE);
  fmtMinutes(rise, buf, sizeof buf);
  gfx.drawString(buf, x + TILE_W - 7, y + b1);
  fmtMinutes(set, buf, sizeof buf);
  gfx.drawString(buf, x + TILE_W - 7, y + b2);
  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString("RISE", x + 7, y + b1 - 5);
  gfx.drawString("SET", x + 7, y + b2 - 5);

  (void)pct; (void)phase;
}

// ---------------- air quality (Open-Meteo, no key) ----------------
#if DEMO_MODE
int aqi = 42;
#else
int aqi = -1;                                              // US AQI, -1 until the first reading
#endif
uint32_t aqiNext = 0;

void aqiLook(int v, const char** label, uint16_t* col) {
  if (v < 0)        { *label = "--";         *col = P.muted; }
  else if (v <= 50) { *label = "Good";       *col = P.up; }
  else if (v <= 100){ *label = "Moderate";   *col = gfx.color565(250, 204, 21); }
  else if (v <= 150){ *label = "Sensitive";  *col = gfx.color565(251, 146, 60); }
  else if (v <= 200){ *label = "Unhealthy";  *col = P.down; }
  else if (v <= 300){ *label = "Very bad";   *col = gfx.color565(167, 139, 250); }
  else              { *label = "Hazardous";  *col = gfx.color565(190, 24, 93); }
}

void drawAir(int i) {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  int x, y, h;
  tileGeom(i, &x, &y, &h);
  gfx.fillRoundRect(x, y, TILE_W, h, 8, P.panel);
  bool tall = h > 58;
  int bb = tall ? 37 : 36, sm = tall ? 49 : 45;             // baseline of the big number, centre of the small line
  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString("AIR QUALITY", x + 7, y + 9);
  const char* lab; uint16_t col;
  aqiLook(aqi, &lab, &col);
  char buf[8];
  if (aqi >= 0) snprintf(buf, sizeof buf, "%d", aqi); else snprintf(buf, sizeof buf, "--");
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(buf, x + 7, y + bb);
  gfx.fillCircle(x + TILE_W - 15, y + bb - 8, 6, col);
  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(aqi >= 0 ? col : P.muted);
  gfx.drawString(aqi >= 0 ? lab : "Loading...", x + 7, y + sm);
}

// ---------------- world clock ----------------
void zoneNow(const char* tz, tm* out) {                    // the time in another city (switches the zone for an instant)
  time_t t;
#if DEMO_MODE
  tm a = nowTime();
  t = mktime(&a);
#else
  t = time(nullptr);
#endif
  char old[64];
  const char* cur = getenv("TZ");
  strlcpy(old, cur ? cur : "", sizeof old);
  setenv("TZ", tz, 1);
  tzset();
  localtime_r(&t, out);
  setenv("TZ", old, 1);
  tzset();
}

void drawWorld(int i) {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  int x, y, h;
  tileGeom(i, &x, &y, &h);
  gfx.fillRoundRect(x, y, TILE_W, h, 8, P.panel);
  bool tall = h > 58;
  int bb = tall ? 37 : 36, sm = tall ? 49 : 45;
  const City &c = WORLD[cfgCity[i] < WORLD_N ? cfgCity[i] : 0];
  tm z, here = nowTime();
  zoneNow(c.tz, &z);
  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString(c.name, x + 7, y + 9);
  const char* when = "";
  if (z.tm_wday != here.tm_wday) when = (z.tm_wday == (here.tm_wday + 1) % 7) ? "Tmrw" : "Yday";
  gfx.setTextDatum(MR_DATUM);
  gfx.drawString(when, x + TILE_W - 7, y + 9);
  int hh = use24h ? z.tm_hour : (z.tm_hour % 12 == 0 ? 12 : z.tm_hour % 12);
  char buf[12];
  snprintf(buf, sizeof buf, use24h ? "%02d:%02d" : "%d:%02d", hh, z.tm_min);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(buf, x + 7, y + bb);
  int tw = gfx.textWidth(buf);
  useSmall();
  gfx.setTextColor(P.muted);
  if (!use24h) {                                           // AM/PM right after the time
    gfx.setTextDatum(BL_DATUM);
    gfx.drawString(z.tm_hour < 12 ? "AM" : "PM", x + 7 + tw + 4, y + bb);
  }
  gfx.setTextDatum(ML_DATUM);
  snprintf(buf, sizeof buf, "%.3s", DAYS[z.tm_wday]);
  gfx.drawString(buf, x + 7, y + sm);
}

void drawStock(int i) {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  Stock &s = stocks[i];
  int x, y, th;
  tileGeom(i, &x, &y, &th);
  uint16_t col = (s.pct >= 0) ? P.up : P.down;
  gfx.fillRoundRect(x, y, TILE_W, th, 8, P.panel);
  int pb = 34, sy = 41;                                    // price baseline, top of the little graph

  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(ML_DATUM);
  gfx.drawString(s.sym, x + 7, y + 11);

  char buf[12];
  if (s.status != 1) {                                    // no real quote to show
    gfx.setTextDatum(MR_DATUM);
    gfx.setTextColor(P.muted);
    if (s.status == 3) gfx.drawString("no key", x + TILE_W - 7, y + 11);
    else if (s.status == 2) gfx.drawString("unknown", x + TILE_W - 7, y + 11);
    useFree(&FreeSansBold9pt7b);
    gfx.setTextDatum(L_BASELINE);
    gfx.drawString("--", x + 7, y + pb);
    return;
  }
  snprintf(buf, sizeof buf, "%.1f%%", fabsf(s.pct));
  gfx.setTextColor(col);
  gfx.setTextDatum(MR_DATUM);
  gfx.drawString(buf, x + TILE_W - 7, y + 11);
  int tw = gfx.textWidth(buf);
  int ax = x + TILE_W - 7 - tw - 9, ay = y + 8;
  if (s.pct >= 0) gfx.fillTriangle(ax, ay + 6, ax + 6, ay + 6, ax + 3, ay, col);
  else            gfx.fillTriangle(ax, ay, ax + 6, ay, ax + 3, ay + 6, col);

  snprintf(buf, sizeof buf, "%.2f", s.price);
  useFree(&FreeSansBold9pt7b);                  // was 12 pt: tiles felt cramped
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(buf, x + 7, y + pb);

  if (s.nSpark >= 2) drawSpark(x + 7, y + sy, TILE_W - 14, 9, s.spark, s.nSpark, col);
}

// ---------------- drawing: sports tiles ----------------
void drawSport(int i) {
  if (sleepMode) return;                                  // sleep mode draws its own screen
  League &L = leagues[i];
  int x, y, th;
  tileGeom(i, &x, &y, &th);
  gfx.fillRoundRect(x, y, TILE_W, th, 8, P.panel);
  bool tall = th > 58;                                     // 61-high tiles keep the old spacing; the 56-high top row is packed tighter
  int bb = tall ? 41 : 36, sm = tall ? 53 : 45;            // big number baseline, small line centre (season countdown)
  int l1 = tall ? 36 : 30, l2 = tall ? 53 : 49;            // baselines of the two team lines
  const char* nm = L.showName ? L.showName : L.name;      // stand-in league name while off-season
  if (L.n == 0) {                                         // nothing to show (yet)
    useSmall();
    gfx.setTextDatum(ML_DATUM);
    gfx.setTextColor(P.muted);
    gfx.drawString(nm, x + 7, y + 9);
    if (L.off && !L.showPath) {                           // off-season, no stand-in: count down to the season
      char num[8];
      snprintf(num, sizeof num, "%d", (int)L.daysTo);
      useFree(&FreeSansBold12pt7b);
      gfx.setTextDatum(C_BASELINE);
      gfx.setTextColor(P.text);
      gfx.drawString(num, x + TILE_W / 2, y + bb);
      useSmall();
      gfx.setTextDatum(MC_DATUM);
      gfx.setTextColor(P.muted);
      gfx.drawString(L.daysTo == 1 ? "day to start" : "days to start", x + TILE_W / 2, y + sm);
      return;
    }
    gfx.setTextDatum(MC_DATUM);
    gfx.drawString(L.last == 0 && L.nextFetch == 0 ? "Loading..." : "No games", x + TILE_W / 2, y + (tall ? 36 : 34));
    return;
  }
  const Game &g = L.games[L.idx];

  useSmall();
  gfx.setTextDatum(ML_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString(nm, x + 7, y + 9);

  bool upcoming = g.state == 0 && g.status[0] && strpbrk(g.status, "0123456789") &&
                  (g.status[strlen(g.status) - 1] == 'A' || g.status[strlen(g.status) - 1] == 'P');
  gfx.setTextDatum(MR_DATUM);
  gfx.setTextColor(g.state == 1 ? P.accent : P.muted);
  char st[12];
  strlcpy(st, g.status, sizeof st);
  if (upcoming) st[strlen(st) - 1] = 0;                     // show "Sun 11:00", without the A / P
  int edge = upcoming ? 4 : 7;                             // start times sit a little closer to the edge so "Sun 11:00A" fits
  int maxW = TILE_W - 7 - edge - gfx.textWidth(nm) - (upcoming ? 4 : 8) - (g.state == 1 ? 8 : 0);
  if (g.state == 0 && gfx.textWidth(st) > maxW) {         // too wide: drop the weekday, keep the time
    char* sp = strchr(st, ' ');
    if (sp) memmove(st, sp + 1, strlen(sp));
  }
  while (strlen(st) > 1 && gfx.textWidth(st) > maxW) st[strlen(st) - 1] = 0;   // never run into the league name
  gfx.drawString(st, x + TILE_W - edge, y + 9);
  if (g.state == 1) {
    int sw = gfx.textWidth(st);
    gfx.fillCircle(x + TILE_W - 7 - sw - 5, y + 9, 2, P.accent);
  }

  bool awayWins = g.awayScore > g.homeScore, homeWins = g.homeScore > g.awayScore;
  uint16_t awayCol = P.text, homeCol = P.text;
  if (g.state == 2) { awayCol = awayWins ? P.text : P.muted; homeCol = homeWins ? P.text : P.muted; }

  char sc[6];
  useFree(&FreeSansBold9pt7b);
  gfx.setTextDatum(L_BASELINE);
  gfx.setTextColor(awayCol); gfx.drawString(g.away, x + 7, y + l1);
  gfx.setTextColor(homeCol); gfx.drawString(g.home, x + 7, y + l2);

  gfx.setTextDatum(R_BASELINE);
  if (g.state == 0) {
    gfx.setTextColor(P.muted);
    gfx.drawString("-", x + TILE_W - 7, y + l1);
    gfx.drawString("-", x + TILE_W - 7, y + l2);
  } else {
    snprintf(sc, sizeof sc, "%d", g.awayScore);
    gfx.setTextColor(awayCol); gfx.drawString(sc, x + TILE_W - 7, y + l1);
    snprintf(sc, sizeof sc, "%d", g.homeScore);
    gfx.setTextColor(homeCol); gfx.drawString(sc, x + TILE_W - 7, y + l2);
  }
}

void drawTile(int i) {
  switch (cfgType[i]) {
    case TT_STOCK: drawStock(i); break;
    case TT_SUN:   drawSun(i);   break;
    case TT_AIR:   drawAir(i);   break;
    case TT_WORLD: drawWorld(i); break;
    default:       drawSport(i); break;
  }
  xmasSnowCap(i);                                           // Christmas Day: snow piled on top
}

void redrawAll() {
  if (sleepMode) { drawSleep(); return; }
  gfx.fillScreen(P.bg);
  drawClock();
  drawPill();
  drawWeather();
  for (int i = 0; i < 6; i++) drawTile(i);
  if (xmasSnow()) xmasGround(-1000);
  if (xmLightsOn()) xmDrawLights();
}

// day look from sunrise until sunset at your location (falls back to 7 AM - 7 PM if the sun never rises or sets)
bool isDaytime(const tm& n) {
#if DEMO_MODE
  float lat = WX_LAT, lon = WX_LON;
#else
  float lat = cfgLat, lon = cfgLon;
#endif
  int rise, set;
  sunTimes(dayNum(n.tm_year + 1900, n.tm_mon + 1, n.tm_mday), lat, lon, utcOffsetMin(), &rise, &set);
  int now = n.tm_hour * 60 + n.tm_min;
  if (rise < 0 || set < 0) return n.tm_hour >= 7 && n.tm_hour < 19;
  if (rise <= set) return now >= rise && now < set;
  return now >= rise || now < set;
}

// re-check the time: switch day/night look if needed, otherwise just redraw the clock
void refreshTimeUI() {
  tm n = nowTime();
  lastMinute = n.tm_min;
  if (sleepMode) { drawSleep(); return; }                 // sleep mode: redraw (and pixel-shift) once a minute
  bool day = isDaytime(n);
#if !DEMO_MODE
  int pillChanged = rebuildPill();                        // drops events that have started, updates "Today"/"Tmrw"
#else
  int pillChanged = 0;
#endif
  if (day != isDay) { setPalette(day); redrawAll(); }
  else {
    drawClock();
    if (pillChanged) drawPill();
    for (int i = 0; i < 6; i++) if (cfgType[i] == TT_SUN || cfgType[i] == TT_WORLD) drawTile(i);   // minute-based tiles
  }
}

// ---------------- light sensor (the small LDR on the board, wired to GPIO 34) ----------------
const int LDR_PIN = 34;
int ldrRead() {                                            // average of 8 readings, 0..4095
  long sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(LDR_PIN);
  return (int)(sum / 8);
}

// ---------------- auto brightness and sleep mode (light sensor) ----------------
// Readings from the sensor: low = bright, high = dark. These numbers were measured on the bare board; measured again
// inside the case (the sensor sees through a small hole) they may need changing - Settings, Brightness shows the live reading.
#ifndef LDR_FULL_BELOW
#define LDR_FULL_BELOW 650        // at or below this the screen is at full brightness
#endif
#ifndef LDR_SLEEP_ABOVE
#define LDR_SLEEP_ABOVE 1500      // above this (for SLEEP_ENTER_MS) sleep mode starts
#endif
#ifndef LDR_DAY_BELOW
#define LDR_DAY_BELOW 1400        // below this (for SLEEP_EXIT_MS) sleep mode ends. Close to the sleep level on purpose: in sleep mode the backlight is dim, so the sensor reads higher than in the same room when awake
#endif
#ifndef AUTO_MIN_BRI
#define AUTO_MIN_BRI 35           // dimmest the screen gets with Auto before sleep mode (%)
#endif
#ifndef SLEEP_BRI
#define SLEEP_BRI 20              // screen brightness in sleep mode (%)
#endif
const uint32_t SLEEP_ENTER_MS = 20000UL, SLEEP_EXIT_MS = 8000UL, SLEEP_WAKE_MS = 60000UL;
float ldrEma = -1;
int autoBri = 100;
uint32_t sleepSince = 0, daySince = 0, wakeUntil = 0, lastLdrTick = 0;

void drawSleep() {
  static const int8_t OX[8] = {0, 5, 9, 5, 0, -5, -9, -5};          // pixel shift: a different spot each minute
  static const int8_t OY[8] = {0, 4, 0, -4, 0, 4, 0, -4};
  tm n = nowTime();
  int k = n.tm_min % 8, ox = OX[k], oy = OY[k];
  gfx.fillScreen(P.bg);
  if (!timeValid()) {
    useFree(&FreeSans9pt7b);
    gfx.setTextColor(P.muted);
    gfx.setTextDatum(MC_DATUM);
    gfx.drawString("Getting the time...", 160, 120);
    return;
  }
  char buf[32];
  snprintf(buf, sizeof buf, "%.3s, %.3s %d", DAYS[n.tm_wday], MONTHS[n.tm_mon], n.tm_mday);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(C_BASELINE);
  gfx.drawString(buf, 160 + ox, 58 + oy);

  int h = use24h ? n.tm_hour : (n.tm_hour % 12 == 0 ? 12 : n.tm_hour % 12);
  snprintf(buf, sizeof buf, use24h ? "%02d:%02d" : "%d:%02d", h, n.tm_min);
  useFree(&FreeSansBold24pt7b);
  gfx.setTextSize(2);                                       // double size clock
  int tw = gfx.textWidth(buf);
  int ampmW = 0;
  if (!use24h) {
    useFree(&FreeSansBold12pt7b);
    ampmW = gfx.textWidth("PM") + 8;
    useFree(&FreeSansBold24pt7b);
    gfx.setTextSize(2);
  }
  int x0 = (320 - tw - ampmW) / 2 + ox;
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(buf, x0, 148 + oy);
  if (!use24h) {
    useFree(&FreeSansBold12pt7b);
    gfx.setTextColor(P.text);                               // sleep screen only: AM/PM in the clock's colour so it is easy to read in the dark
    gfx.drawString(n.tm_hour >= 12 ? "PM" : "AM", x0 + tw + 8, 148 + oy);
  }

  drawWeatherIcon(92 + ox, 196 + oy, wx.cond, true);        // weather row
  snprintf(buf, sizeof buf, "%d", wx.temp);
  useFree(&FreeSansBold18pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(buf, 128 + ox, 206 + oy);
  int ttw = gfx.textWidth(buf);
  gfx.drawCircle(128 + ox + ttw + 5, 188 + oy, 3, P.text);
  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.muted);
  gfx.drawString(wx.cond == 0 ? "Clear" : WX_TEXT[wx.cond], 128 + ox + ttw + 16, 198 + oy);
  snprintf(buf, sizeof buf, "H %d   L %d", wx.hi, wx.lo);
  useSmall();
  gfx.drawString(buf, 128 + ox, 224 + oy);
}

void enterSleep() {
#if !DEMO_MODE
  if (mode == MODE_NEWS) mode = MODE_MAIN;                  // news reader left open: the clock takes over, and stays on its main screen when the light comes back
#endif
  sleepMode = true;
  sleepSince = daySince = 0;
  setPalette(false);                                        // night colours whatever the clock says
  setBacklight(SLEEP_BRI);
  drawSleep();
}

void exitSleep() {
  sleepMode = false;
  sleepSince = daySince = 0;
  autoBri = SLEEP_BRI;                                      // brighten up smoothly from the sleep level
  setBacklight(briIdx < BRI_N ? BRI_OPTS[briIdx] : autoBri);   // a fixed level comes straight back to what you set
  setPalette(timeValid() ? isDaytime(nowTime()) : false);
  if (mode == MODE_MAIN) redrawAll();
}

void lightTick() {                                          // called from loop(): about twice a second
  uint32_t now = millis();
  if (now - lastLdrTick < 500) return;
  lastLdrTick = now;
  int raw = ldrRead();
  ldrEma = ldrEma < 0 ? raw : ldrEma * 0.8f + raw * 0.2f;
  if (mode != MODE_MAIN && mode != MODE_NEWS) return;       // the news reader dims and sleeps like the clock does
  bool dark = ldrEma > LDR_SLEEP_ABOVE, light = ldrEma < LDR_DAY_BELOW;
  if (!sleepMode) {
    if (now < wakeUntil) dark = false;                      // you just tapped the screen: stay awake for a minute
    if (dark) {
      if (!sleepSince) sleepSince = now;
      if (now - sleepSince > SLEEP_ENTER_MS) { enterSleep(); return; }
    } else sleepSince = 0;
    if (briIdx >= BRI_N) {                                  // only Auto follows the room light; a fixed level stays where you set it (sleep mode still works)
      int dimTop = LDR_SLEEP_ABOVE;                                                  // Auto reaches its dimmest at the sleep level
      float t = constrain((ldrEma - LDR_FULL_BELOW) / (float)(dimTop - LDR_FULL_BELOW), 0.0f, 1.0f);
      int target = 100 - (int)(t * (100 - AUTO_MIN_BRI));
      if (target > autoBri) autoBri = min(autoBri + 3, target);
      else if (target < autoBri) autoBri = max(autoBri - 3, target);
      setBacklight(autoBri);
    }
  } else {
    if (light) {
      if (!daySince) daySince = now;
      if (now - daySince > SLEEP_EXIT_MS) exitSleep();
    } else daySince = 0;
  }
}

// ---------------- holiday animation: three ghosts rising up the screen (Halloween) ----------------
// Runs on the quarter hours on Halloween, only after dark and never in sleep mode.
// Each frame puts back what is underneath a ghost (by redrawing just that small area) and draws the ghost on top.
#ifndef GHOST_EVERY_MIN
#define GHOST_EVERY_MIN 15        // minutes between ghost visits on Halloween evening
#endif
const uint32_t GHOST_FRAME_MS = 60;     // time per animation frame
const uint32_t GHOST_RISE_MS = 7000;    // time for one ghost to rise from the bottom to the top
const uint32_t GHOST_GAP_MS = 2200;     // each next ghost starts this much later
const int GHOST_W = 40, GHOST_H = 48;   // size of the ghost sprite

// three different ghosts: 0 = classic "oooh", 1 = round orange cyclops, 2 = small purple grinner
// They only appear at night, so they use bright night colours. Each one is drawn into a small sprite, the body is
// thinned to a checkerboard (so the clock, stocks and scores show through), and the sprite is pushed to the screen.
const uint16_t GHOST_KEY = 0x0001;                          // "see-through" colour, never used by a ghost
void drawGhost(TFT_eSPI& g, int kind, int ph) {
  uint16_t e = g.color565(20, 24, 40);
  if (kind == 0) {
    uint16_t c = g.color565(228, 236, 255);
    g.fillCircle(17, 17, 17, c);                            // head
    g.fillRect(0, 17, 35, 17, c);                           // body
    for (int i = 0; i < 4; i++)                             // wavy hem, wobbling
      g.fillCircle(4 + i * 9, 34 + (((i + ph) & 1) ? 4 : 0), 5, c);
    g.fillCircle(11, 16, 3, e);                             // eyes
    g.fillCircle(24, 16, 3, e);
    g.fillCircle(17, 25, (ph & 1) ? 3 : 2, e);              // "oooh" mouth
  } else if (kind == 1) {
    uint16_t c = g.color565(255, 176, 80);                  // orange
    g.fillEllipse(18, 22, 18, 20, c);                       // round, chubby body
    g.fillRect(0, 22, 37, 14, c);
    for (int i = 0; i < 5; i++)                             // scalloped hem
      g.fillCircle(4 + i * 7, 38 + (((i + ph) & 1) ? 3 : 0), 4, c);
    g.fillCircle(18, 16, 8, TFT_WHITE);                     // one big eye (cyclops)
    g.fillCircle(18 + ((ph & 1) ? 2 : -2), 16, 4, e);
    g.drawLine(11, 29, 15, 32, e);                          // wiggly smile
    g.drawLine(15, 32, 21, 32, e);
    g.drawLine(21, 32, 25, 29, e);
  } else {
    uint16_t c = g.color565(236, 196, 255);
    g.fillCircle(15, 15, 15, c);                            // small round ghost
    g.fillRect(0, 15, 31, 16, c);
    for (int i = 0; i < 4; i++) {                           // pointy hem
      int tx = i * 8;
      g.fillTriangle(tx, 30, tx + 8, 30, tx + 4, 39 + (((i + ph) & 1) ? 2 : 0), c);
    }
    g.drawLine(6, 8, 12, 12, e);                            // angry brows
    g.drawLine(25, 8, 19, 12, e);
    g.fillCircle(10, 15, 2, e);                             // eyes
    g.fillCircle(21, 15, 2, e);
    g.fillRoundRect(7, 21, 17, 6, 3, e);                    // grin
    g.fillTriangle(10, 21, 14, 21, 12, 25, c);              // two teeth
    g.fillTriangle(17, 21, 21, 21, 19, 25, c);
  }
}

TFT_eSprite ghostSpr = TFT_eSprite(&tft);
bool ghostSprOk = false;
void showGhost(int kind, int x, int y, int ph) {
  if (!ghostSprOk) {                                        // no memory for the sprite: draw a solid ghost straight on the screen
    gfx.setViewport(x, y, GHOST_W, GHOST_H, true);
    drawGhost(tft, kind, ph);
    gfx.resetViewport();
    return;
  }
  ghostSpr.fillSprite(GHOST_KEY);
  drawGhost(ghostSpr, kind, ph);
  uint16_t eye = ghostSpr.color565(20, 24, 40);
  for (int j = 0; j < GHOST_H; j++)
    for (int i = 0; i < GHOST_W; i++)
      if ((x + i + y + j) & 1) {                            // every other dot: let the screen show through
        uint16_t p = ghostSpr.readPixel(i, j);
        if (p != GHOST_KEY && p != eye && p != TFT_WHITE) ghostSpr.drawPixel(i, j, GHOST_KEY);   // eyes and mouth stay solid
      }
  ghostSpr.pushSprite(x, y, GHOST_KEY);
}

void restorePill() {                                        // the strip's look without rebuilding it
  if (cfgPill == 2) return;
  uint8_t kind = calN ? cal[calIdx].kind : 0;
  const char* when = calN ? cal[calIdx].when : "";
  gfx.fillRoundRect(PAD, PILL_Y, LEFT_W, PILL_H, 8, P.panel);
  drawCalIcon(kind, PAD + 13, PILL_Y + 8, (kind == 1) ? P.pink : P.accent);
  useSmall();
  gfx.setTextDatum(MR_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString(when, PAD + LEFT_W - 9, PILL_Y + 8);
  if (pillSprOk) gfx.pushSpr(pillSpr, pillX, PILL_Y + 2);
}

void drawSceneRect(int x0, int y0, int x1, int y1, int parts = 15) {   // background + whatever belongs in this rectangle, on the current gfx target
  // parts (add up): 1 = tiles, 2 = weather card, 4 = Christmas ground snow, 8 = December lights, 16 = don't paint the background first. The clock and calendar strip are always drawn.
  auto hit = [&](int rx, int ry, int rw, int rh) { return !(x1 <= rx || x0 >= rx + rw || y1 <= ry || y0 >= ry + rh); };
  if (!(parts & 16)) gfx.fillRect(x0, y0, x1 - x0, y1 - y0, P.bg);   // (parts & 16: the caller has already painted the background)
  if (hit(PAD, ROW1_Y - 6, LEFT_W, 72)) drawClock();
  if (hit(PAD, PILL_Y, LEFT_W, PILL_H)) restorePill();
  if ((parts & 2) && hit(WX, ROW1_Y, WW, ROW1_H)) drawWeather();
  if (parts & 1) for (int i = 0; i < 6; i++) {
    int tx, ty, th;
    tileGeom(i, &tx, &ty, &th);
    if (hit(tx, ty - 12, TILE_W, th + 12)) drawTile(i);       // 12 rows above: Christmas snow piled on the tile
  }
  if ((parts & 4) && y1 > 224 && xmasSnow()) xmasGround(-1000);
  if ((parts & 8) && y0 < 24 && xmLightsOn()) xmDrawLights();
}

void restoreRect(int x0, int y0, int x1, int y1) {          // redraw what belongs in this rectangle, straight on the screen
  x0 = max(x0, 0); y0 = max(y0, 0); x1 = min(x1, 320); y1 = min(y1, 240);
  if (x1 <= x0 || y1 <= y0) return;
  gfx.setViewport(x0, y0, x1 - x0, y1 - y0, false);         // everything below is clipped to this rectangle
  drawSceneRect(x0, y0, x1, y1);
  gfx.resetViewport();
}

bool ghostsRunning = false;
void runGhosts() {
  if (sleepMode) { Serial.println("ghosts: skipped, sleep mode is on"); return; }
  ghostSpr.setColorDepth(16);
  ghostSprOk = (ghostSpr.createSprite(GHOST_W, GHOST_H) != nullptr);
  Serial.printf("ghosts: start, sprite %s, free heap %u\n", ghostSprOk ? "ok" : "FAILED (drawing solid ghosts)", (unsigned)ESP.getFreeHeap());
  ghostsRunning = true;
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }   // the tap that started the show must lift first, or it would end the show at once
  delay(150);
  const int lane[3] = {24, 138, 246};                       // where each ghost rises, left to right
  int px[3] = {0, 0, 0}, py[3] = {0, 0, 0};
  bool on[3] = {false, false, false};
  bool aborted = false;
  uint32_t t0 = millis();
  while (millis() - t0 < GHOST_RISE_MS + 2 * GHOST_GAP_MS + 400) {
    uint32_t fs = millis();
    lightTick();                                            // the room went bright/dark: sleep mode may take over
    if (sleepMode || ts.touched()) { aborted = true; break; }   // sleep mode or a tap ends the show
    int el = (int)(fs - t0);
    for (int g = 0; g < 3; g++) {
      int eg = el - g * (int)GHOST_GAP_MS;
      bool visible = eg >= 0 && eg <= (int)GHOST_RISE_MS;
      if (!visible) {
        if (on[g]) { restoreRect(px[g] - 6, py[g] - 6, px[g] + GHOST_W + 6, py[g] + GHOST_H + 6); on[g] = false; }
        continue;
      }
      int ny = 245 - (int)((long)eg * (245 + GHOST_H + 4) / (long)GHOST_RISE_MS);     // rises from below the screen to above it
      int nx = lane[g] + (int)(10.0f * sinf(eg / 380.0f + g * 2.0f));                 // swaying side to side
      int rx0 = nx, ry0 = ny, rx1 = nx + GHOST_W, ry1 = ny + GHOST_H;
      if (on[g]) { rx0 = min(rx0, px[g]); ry0 = min(ry0, py[g]); rx1 = max(rx1, px[g] + GHOST_W); ry1 = max(ry1, py[g] + GHOST_H); }
      restoreRect(rx0 - 6, ry0 - 6, rx1 + 6, ry1 + 6);
      showGhost(g, nx, ny, (eg / 170) & 1);
      px[g] = nx; py[g] = ny; on[g] = true;
    }
    while (millis() - fs < GHOST_FRAME_MS) delay(2);
  }
  if (ghostSprOk) ghostSpr.deleteSprite();
  ghostSprOk = false;
  ghostsRunning = false;
  if (!sleepMode)                                           // tidy up without a full redraw (that made the screen flicker)
    for (int g = 0; g < 3; g++)
      if (on[g]) restoreRect(px[g] - 6, py[g] - 6, px[g] + GHOST_W + 6, py[g] + GHOST_H + 6);   // only where a ghost was still showing
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }   // wait for the finger to lift
}

// ---------------- Thanksgiving: a turkey runs all over the screen with a chef chasing him ----------------
// On Thanksgiving, on the hour from 8 AM to 9 PM. The turkey strolls, speeds up to a full run, and the chef
// pulls out a carving knife once he is going fast. They run in front of some tiles and behind others.
// A tap or Sleep Mode ends it at once.
#ifndef TK_FIRST_HOUR
#define TK_FIRST_HOUR 8
#endif
#ifndef TK_LAST_HOUR
#define TK_LAST_HOUR 21
#endif
const int TK_W = 40, TK_H = 40, CH_W = 50, CH_H = 58;        // turkey and chef sprite sizes
const uint16_t TK_KEY = 0x0001;                              // "see-through" colour in the sprites
const uint32_t TK_FRAME_MS = 50;
const float TK_VW = 1.0f, TK_VR = 7.4f;                      // walking and running speed (pixels per 60 ms)
const float TK_RAMP = 170.0f;                                // 60 ms steps from a stroll to a full run (about 10 s)
const float TK_KNIFE_AT = 0.75f;                             // the knife comes out at this point of the speed-up
const uint8_t TK_BEHIND = 0x15;                              // tiles 0, 2 and 4 are drawn OVER the characters (bits 0,2,4)

TFT_eSprite tkSpr = TFT_eSprite(&tft), chSpr = TFT_eSprite(&tft);

struct TkCanvas {                                            // drawing helper that can mirror everything left-right
  TFT_eSprite* g; bool fl; int w;
  int mx(int x) { return fl ? w - 1 - x : x; }
  uint16_t c(int r, int gg, int b) { return g->color565(r, gg, b); }
  void rect(int x0, int y0, int x1, int y1, uint16_t col) { g->fillRect(fl ? w - 1 - x1 : x0, y0, x1 - x0 + 1, y1 - y0 + 1, col); }
  void ell(int x0, int y0, int x1, int y1, uint16_t col) { g->fillEllipse(mx((x0 + x1) / 2), (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2, col); }
  void tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col) { g->fillTriangle(mx(x0), y0, mx(x1), y1, mx(x2), y2, col); }
  void line(int x0, int y0, int x1, int y1, int wd, uint16_t col) {
    bool steep = abs(y1 - y0) >= abs(x1 - x0);
    for (int k = 0; k < wd; k++) {
      int o = k - (wd - 1) / 2;
      if (steep) g->drawLine(mx(x0 + o), y0, mx(x1 + o), y1, col); else g->drawLine(mx(x0), y0 + o, mx(x1), y1 + o, col);
    }
  }
};

void drawTurkey(TFT_eSprite& g, bool fl, float ph) {
  TkCanvas k = {&g, fl, TK_W};
  g.fillSprite(TK_KEY);
  uint16_t tail[5] = {k.c(200, 50, 40), k.c(230, 120, 30), k.c(240, 190, 40), k.c(120, 160, 60), k.c(200, 50, 40)};
  for (int i = 0; i < 5; i++) {                              // the fan of tail feathers
    float a0 = 200 + i * 28 - 14, a1 = 200 + i * 28 + 16;
    for (int s = 0; s < 3; s++) {
      float u0 = (a0 + (a1 - a0) * s / 3.0f) * DEG_TO_RAD, u1 = (a0 + (a1 - a0) * (s + 1) / 3.0f) * DEG_TO_RAD;
      k.tri(12, 20, (int)(12 + 12 * cosf(u0)), (int)(20 + 14 * sinf(u0)), (int)(12 + 12 * cosf(u1)), (int)(20 + 14 * sinf(u1)), tail[i]);
    }
  }
  uint16_t brown = k.c(120, 70, 35);
  k.ell(10, 16, 30, 32, brown);                              // body
  k.ell(24, 8, 34, 18, brown);                               // head
  k.ell(28, 9, 33, 14, k.c(150, 100, 60));
  k.rect(30, 10, 31, 11, 0x0000);                            // eye
  k.tri(33, 12, 38, 14, 33, 15, k.c(240, 180, 40));          // beak
  k.rect(32, 15, 33, 19, k.c(210, 30, 30));                  // wattle
  int o = (int)(4 * sinf(ph * 1.6f));
  uint16_t leg = k.c(230, 160, 40);
  k.line(17, 32, 17 + o, 38, 2, leg); k.line(17 + o, 38, 20 + o, 38, 2, leg);
  k.line(23, 32, 23 - o, 38, 2, leg); k.line(23 - o, 38, 26 - o, 38, 2, leg);
}

void drawChef(TFT_eSprite& g, bool fl, float ph, float r) {  // r: 0 = arms down, 1 = knife raised
  TkCanvas k = {&g, fl, CH_W};
  g.fillSprite(TK_KEY);
  const int oy = 12;
  uint16_t white = k.c(250, 250, 250), skin = k.c(240, 190, 150), sleeve = k.c(205, 215, 235);
  k.ell(12, oy, 28, oy + 12, white); k.rect(14, oy + 8, 26, oy + 15, white);        // hat
  k.ell(14, oy + 12, 26, oy + 24, skin);                                           // face
  k.rect(19, oy + 17, 20, oy + 18, 0x0000); k.rect(22, oy + 17, 23, oy + 18, 0x0000);
  k.line(17, oy + 22, 24, oy + 21, 1, k.c(120, 50, 40));                           // mouth
  k.rect(13, oy + 24, 27, oy + 38, white);                                         // coat
  k.rect(16, oy + 29, 25, oy + 38, k.c(190, 200, 220));                            // apron
  float sg = sinf(ph * 1.6f);
  int o = (int)(5 * sg);
  uint16_t pants = k.c(60, 60, 70);
  k.line(16, oy + 38, 16 - o, oy + 45, 3, pants); k.line(24, oy + 38, 24 + o, oy + 45, 3, pants);
  int bx = 14 - (int)(3 * sg), by = oy + 36;                                       // back arm swings at his side
  k.line(14, oy + 26, bx, by, 3, sleeve);
  k.rect(bx - 1, by - 1, bx + 1, by + 2, skin);
  const int hx = 31;                                                               // front arm: down at r=0, raised with the knife at r=1
  int hy = oy + 1 + (int)lroundf((int)(2 * sg) * r);
  int ex = (int)((25 + (int)(3 * sg)) * (1 - r) + hx * r), ey = (int)((oy + 36) * (1 - r) + (hy + 2) * r);
  k.line(25, oy + 26, ex, ey, 3, sleeve);
  if (r >= 0.6f) {
    k.rect(hx - 4, hy - 1, hx + 1, hy + 2, k.c(110, 70, 40));                      // handle
    k.rect(hx - 2, hy - 2, hx + 2, hy + 3, skin);                                  // fist
    uint16_t steel = k.c(215, 220, 230);                                           // blade: spine up, edge down
    k.tri(hx + 2, hy - 1, hx + 17, hy - 5, hx + 18, hy - 4, steel);
    k.tri(hx + 2, hy - 1, hx + 18, hy - 4, hx + 14, hy, steel);
    k.tri(hx + 2, hy - 1, hx + 14, hy, hx + 2, hy + 3, steel);
  } else {
    k.rect(ex - 1, ey - 1, ex + 2, ey + 2, skin);                                  // bare hand
  }
}

// the route they run: a smooth curve through these points (turkey's feet), all over the screen
const int TKP_N = 14, TKP_SUB = 24, TKP_PTS = (TKP_N - 1) * TKP_SUB + 1;
const int16_t TKP[TKP_N][2] = {{-40, 92}, {60, 88}, {170, 70}, {290, 100}, {250, 150}, {300, 214}, {200, 226},
                               {120, 160}, {40, 150}, {30, 226}, {120, 226}, {160, 120}, {230, 60}, {380, 90}};
float tkX[TKP_PTS], tkY[TKP_PTS], tkCum[TKP_PTS];
float tkLen = 0;

void tkBuildPath() {
  int n = 0;
  for (int i = 0; i < TKP_N - 1; i++) {                      // Catmull-Rom between the points
    const int16_t *p0 = TKP[max(i - 1, 0)], *p1 = TKP[i], *p2 = TKP[i + 1], *p3 = TKP[min(i + 2, TKP_N - 1)];
    for (int s = 0; s < TKP_SUB; s++) {
      float t = (float)s / TKP_SUB;
      float x = 0.5f * ((2 * p1[0]) + (-p0[0] + p2[0]) * t + (2 * p0[0] - 5 * p1[0] + 4 * p2[0] - p3[0]) * t * t + (-p0[0] + 3 * p1[0] - 3 * p2[0] + p3[0]) * t * t * t);
      float y = 0.5f * ((2 * p1[1]) + (-p0[1] + p2[1]) * t + (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t * t + (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t * t * t);
      tkX[n] = x; tkY[n] = y; n++;
    }
  }
  tkX[n] = TKP[TKP_N - 1][0]; tkY[n] = TKP[TKP_N - 1][1]; n++;
  tkCum[0] = 0;
  for (int i = 1; i < n; i++) tkCum[i] = tkCum[i - 1] + sqrtf((tkX[i] - tkX[i - 1]) * (tkX[i] - tkX[i - 1]) + (tkY[i] - tkY[i - 1]) * (tkY[i] - tkY[i - 1]));
  tkLen = tkCum[n - 1];
}
void tkPosAt(float d, float* x, float* y) {                  // point on the route, d pixels along it
  if (d <= 0) { *x = tkX[0]; *y = tkY[0]; return; }
  if (d >= tkLen) { *x = tkX[TKP_PTS - 1]; *y = tkY[TKP_PTS - 1]; return; }
  int lo = 0, hi = TKP_PTS - 1;
  while (hi - lo > 1) { int mid = (lo + hi) / 2; if (tkCum[mid] <= d) lo = mid; else hi = mid; }
  float f = (d - tkCum[lo]) / max(tkCum[hi] - tkCum[lo], 0.001f);
  *x = tkX[lo] + (tkX[hi] - tkX[lo]) * f; *y = tkY[lo] + (tkY[hi] - tkY[lo]) * f;
}

// Put a character on the screen: draw it, then cut out the parts that sit behind a tile (so there is no flicker).
void tkShow(TFT_eSprite& spr, int sx, int sy, int w, int h) {
  for (int i = 0; i < 6; i++) {
    if (!(TK_BEHIND & (1 << i))) continue;
    int tx, ty, th;
    tileGeom(i, &tx, &ty, &th);
    if (tx < sx + w && tx + TILE_W > sx && ty < sy + h && ty + th > sy) spr.fillRect(tx - sx, ty - sy, TILE_W, th, TK_KEY);
  }
  spr.pushSprite(sx, sy, TK_KEY);
}

TFT_eSprite compSpr = TFT_eSprite(&tft);                     // off-screen picture of the patch being redrawn

// Redraw one patch of the screen with the characters on it. The patch is built off-screen (background, tiles, characters,
// then the tiles they run behind) and sent to the screen in one go, so nothing flashes.
void tkPatch(int x0, int y0, int x1, int y1, bool showT, int tx, int ty, bool showC, int cx, int cy) {
  x0 = max(x0, 0); y0 = max(y0, 0); x1 = min(x1, 320); y1 = min(y1, 240);
  if (x1 <= x0 || y1 <= y0) return;
  compSpr.setColorDepth(16);
  if (compSpr.createSprite(x1 - x0, y1 - y0) == nullptr) {  // no memory for the patch: draw straight on the screen instead
    restoreRect(x0, y0, x1, y1);
    if (showT) tkShow(tkSpr, tx, ty, TK_W, TK_H);
    if (showC) tkShow(chSpr, cx, cy, CH_W, CH_H);
    return;
  }
  gfx.target(&compSpr, x0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  drawSceneRect(x0, y0, x1, y1);
  if (showT) tkSpr.pushToSprite(&compSpr, tx - x0, ty - y0, TK_KEY);
  if (showC) chSpr.pushToSprite(&compSpr, cx - x0, cy - y0, TK_KEY);
  for (int i = 0; i < 6; i++) {                             // the tiles they run behind are drawn over them
    if (!(TK_BEHIND & (1 << i))) continue;
    int bx, by, bh;
    tileGeom(i, &bx, &by, &bh);
    if (bx < x1 && bx + TILE_W > x0 && by < y1 && by + bh > y0) drawTile(i);
  }
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(x0, y0);
  compSpr.deleteSprite();
}

bool tkRunning = false;
void runThanksgiving() {
  if (sleepMode) return;
  tkSpr.setColorDepth(16); chSpr.setColorDepth(16);
  bool ok = (tkSpr.createSprite(TK_W, TK_H) != nullptr);
  if (ok) ok = (chSpr.createSprite(CH_W, CH_H) != nullptr);
  Serial.printf("thanksgiving: start, sprites %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { tkSpr.deleteSprite(); chSpr.deleteSprite(); return; }
  tkBuildPath();
  tkRunning = true;
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }   // the tap that started the show must lift first
  delay(150);
  int tx = 0, ty = 0, cx = 0, cy = 0;                        // top-left of each sprite on the last frame
  bool tOn = false, cOn = false, aborted = false;
  float f = 0, sd = 0, ph = 0;                               // f counts 60 ms steps, so the speed doesn't depend on how fast the screen redraws
  uint32_t last = millis();
  while (true) {
    uint32_t fs = millis();
    lightTick();
    if (sleepMode || ts.touched()) { aborted = true; break; }
    float dt = min((fs - last) / 60.0f, 3.0f);
    last = fs;
    f += dt;
    float uu = min(1.0f, f / TK_RAMP); uu = uu * uu * (3 - 2 * uu);          // smooth speed-up
    float v = TK_VW + (TK_VR - TK_VW) * uu;
    sd += v * dt;
    ph += (0.12f + v * 0.045f) * dt * 3.2f;
    float lag = 30 + 30 * uu;
    float r = constrain((uu - TK_KNIFE_AT) / 0.12f, 0.0f, 1.0f);
    float cd = sd - lag;
    if (cd > tkLen + 40) break;

    float x, y, xa, ya, xb, yb;                              // turkey
    tkPosAt(sd, &x, &y); tkPosAt(sd + 6, &xa, &ya); tkPosAt(sd - 6, &xb, &yb);
    bool tFlip = (xa - xb) < 0;
    int ntx = (int)x - TK_W / 2, nty = (int)y - TK_H;
    float x2, y2;                                            // chef
    tkPosAt(cd, &x2, &y2); tkPosAt(cd + 6, &xa, &ya); tkPosAt(cd - 6, &xb, &yb);
    bool cFlip = (xa - xb) < 0;
    int ncx = (int)x2 - CH_W / 2, ncy = (int)y2 - CH_H;
    bool cShow = cd >= 0;

    drawTurkey(tkSpr, tFlip, ph);
    if (cShow) drawChef(chSpr, cFlip, ph, r);

    int ta = ntx, tb = nty, tc = ntx + TK_W, td = nty + TK_H;                // patch under the turkey: where he was and where he is now
    if (tOn) { ta = min(ta, tx); tb = min(tb, ty); tc = max(tc, tx + TK_W); td = max(td, ty + TK_H); }
    int ca = ncx, cb = ncy, cc = ncx + CH_W, cdd = ncy + CH_H;               // patch under the chef
    if (cOn) { ca = min(ca, cx); cb = min(cb, cy); cc = max(cc, cx + CH_W); cdd = max(cdd, cy + CH_H); }
    bool cPatch = cShow || cOn;
    bool closeBy = cPatch && ta < cc + 2 && tc > ca - 2 && tb < cdd + 2 && td > cb - 2;      // the two patches overlap or touch
    if (closeBy && (long)(max(tc, cc) - min(ta, ca)) * (max(td, cdd) - min(tb, cb)) <= 12000) {
      tkPatch(min(ta, ca) - 1, min(tb, cb) - 1, max(tc, cc) + 1, max(td, cdd) + 1, true, ntx, nty, cShow, ncx, ncy);   // one patch for both
    } else {
      tkPatch(ta - 1, tb - 1, tc + 1, td + 1, true, ntx, nty, cShow, ncx, ncy);
      if (cPatch) tkPatch(ca - 1, cb - 1, cc + 1, cdd + 1, true, ntx, nty, cShow, ncx, ncy);
    }
    tx = ntx; ty = nty; tOn = true;
    if (cShow) { cx = ncx; cy = ncy; cOn = true; }
    while (millis() - fs < TK_FRAME_MS) delay(2);
  }
  tkSpr.deleteSprite(); chSpr.deleteSprite();
  tkRunning = false;
  if (!sleepMode) {                                          // tidy up without a full redraw
    if (tOn) tkPatch(tx - 1, ty - 1, tx + TK_W + 1, ty + TK_H + 1, false, 0, 0, false, 0, 0);
    if (cOn) tkPatch(cx - 1, cy - 1, cx + CH_W + 1, cy + CH_H + 1, false, 0, 0, false, 0, 0);
  }
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }   // wait for the finger to lift
}

// ---------------- New Year's Eve fireworks ----------------
// 1) The midnight countdown: starts at 11:59:42 PM on Dec 31, counts 10..1 from 11:59:50, then a big finale at midnight.
//    It plays in ANY mode (even sleep mode) and is the one animation allowed there. A tap ends it.
// 2) A smaller show on the hour on Dec 31, only after dark (the night cycle), never in sleep mode.
// Rockets arc, drift and corkscrew up from the bottom and the sides. A rocket and its burst stay on the layer they launched on
// (behind the tiles or in front of them). Only falling embers that drift out into a gap can move to the front.
const int FW_STRIP = 24;                                     // the screen is redrawn in 24-row strips (small sprite, no flicker)
const uint32_t FW_STEP_MS = 70;                              // one physics step
const int FW_NR = 10, FW_NP = 220;
struct FwRocket { float x, y, vx, vy, ty, ph; int16_t tx[9], tyy[9]; uint8_t nt, mode, kind, pal; bool front, live; };
struct FwPart { float x, y, vx, vy, fric, g; int16_t px[3], py[3]; uint8_t life, cr, cg, cb; bool front, wide, live; };
bool fwJuly = false;                                          // true on the 4th of July: the countdown ends at 10:00 PM and says HAPPY 4TH OF JULY
FwRocket* fwR = nullptr;
FwPart* fwP = nullptr;
const uint8_t FW_PAL[6][2][3] = {
  {{255, 80, 80}, {255, 200, 120}}, {{90, 170, 255}, {200, 230, 255}}, {{255, 210, 70}, {255, 245, 170}},
  {{90, 230, 140}, {200, 255, 210}}, {{230, 110, 255}, {255, 190, 255}}, {{255, 255, 255}, {200, 220, 255}}};
float fwRand(float a, float b) { return a + (b - a) * (esp_random() / 4294967295.0f); }
uint16_t fwCol(int r, int g, int b, float k) { k = powf(max(k, 0.0f), 0.55f); return gfx.color565((uint8_t)(r * k), (uint8_t)(g * k), (uint8_t)(b * k)); }   // gamma lift: the little screen's dim shades vanish otherwise

void fwLaunch(bool front, int kind, float tyLo, float tyHi) {
  for (int i = 0; i < FW_NR; i++) if (!fwR[i].live) {
    FwRocket& r = fwR[i];
    int m = esp_random() % 5;                                // 0,1 arc  2 corkscrew  3 fan  4 from a side edge
    r.mode = (m < 2) ? 0 : (m == 2 ? 1 : (m == 3 ? 2 : 3));
    r.x = fwRand(20, 300); r.vx = fwRand(-1.6f, 1.6f);
    if (r.mode == 3) { bool l = esp_random() & 1; r.x = l ? -5 : 325; r.vx = (l ? 1 : -1) * fwRand(1.4f, 2.4f); }
    if (r.mode == 2) r.vx = ((esp_random() & 1) ? 1 : -1) * fwRand(1.0f, 1.8f);
    r.y = 245; r.vy = -fwRand(4.2f, 5.6f); r.ph = fwRand(0, 6.28f);
    r.ty = front ? fwRand(max(tyLo, 55.0f), max(tyHi, 150.0f)) : fwRand(tyLo, tyHi);
    r.nt = 0; r.front = front; r.live = true;
    r.kind = (kind >= 0) ? kind : (esp_random() % 4);        // 0 peony 1 ring 2 willow 3 double
    r.pal = esp_random() % 6;
    return;
  }
}
void fwAddPart(float x, float y, float vx, float vy, int life, const uint8_t* c, float g, float fric, bool front, bool wide) {
  for (int i = 0; i < FW_NP; i++) if (!fwP[i].live) {
    FwPart& p = fwP[i];
    p.x = x; p.y = y; p.vx = vx; p.vy = vy; p.life = life; p.g = g; p.fric = fric; p.front = front; p.wide = wide; p.live = true;
    p.cr = c[0]; p.cg = c[1]; p.cb = c[2];
    for (int k = 0; k < 3; k++) { p.px[k] = (int16_t)x; p.py[k] = (int16_t)y; }
    return;
  }
}
void fwBurst(const FwRocket& r, float scale) {
  const uint8_t* c1 = FW_PAL[r.pal][0]; const uint8_t* c2 = FW_PAL[r.pal][1];
  static const uint8_t WHITE[3] = {255, 255, 255};
  int n = (r.kind == 2) ? 28 : 34;
  float k = (r.front ? 1.15f : 0.8f) * scale;                // bursts in front are bigger and brighter, bursts behind smaller and dimmer
  for (int i = 0; i < n; i++) {
    float a = (float)i / n * 6.2832f + fwRand(-0.08f, 0.08f);
    float sp = (r.kind == 0 || r.kind == 3) ? fwRand(2.2f, 3.8f) : (r.kind == 1 ? 3.3f : fwRand(1.6f, 3.2f));
    uint8_t c[3]; const uint8_t* s = (i & 1) ? c1 : c2;
    float dim = r.front ? 1.0f : 0.92f;
    c[0] = s[0] * dim; c[1] = s[1] * dim; c[2] = s[2] * dim;
    fwAddPart(r.x, r.y, cosf(a) * sp * k, sinf(a) * sp * k, 34 + esp_random() % 15, c, r.kind == 2 ? 0.07f : 0.045f, r.kind == 2 ? 0.975f : 0.985f, r.front, r.kind == 2);
    if (r.kind == 3 && i % 2 == 0) { uint8_t w[3] = {(uint8_t)(255 * dim), (uint8_t)(255 * dim), (uint8_t)(255 * dim)}; fwAddPart(r.x, r.y, cosf(a) * k, sinf(a) * k, 26 + esp_random() % 11, w, 0.04f, 0.985f, r.front, false); }
  }
  (void)WHITE;
}
bool fwOverTile(float x, float y) {                          // is this point over a tile or the weather panel?
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (x >= tx - 2 && x <= tx + TILE_W + 2 && y >= ty - 2 && y <= ty + th + 2) return true; }
  return x >= WX - 2 && x <= WX + WW + 2 && y >= ROW1_Y - 2 && y <= ROW1_Y + ROW1_H + 2;
}
void fwStep(float scale, float tyLo, float tyHi) {
  (void)tyLo; (void)tyHi;
  for (int i = 0; i < FW_NR; i++) if (fwR[i].live) {
    FwRocket& r = fwR[i];
    for (int k = 8; k > 0; k--) { r.tx[k] = r.tx[k - 1]; r.tyy[k] = r.tyy[k - 1]; }
    r.tx[0] = (int16_t)r.x; r.tyy[0] = (int16_t)r.y; if (r.nt < 9) r.nt++;
    float wig = (r.mode == 1) ? 1.7f : (r.mode == 2 ? 0.4f : 0.0f);
    r.x += r.vx + wig * cosf(r.y * 0.22f + r.ph);
    r.y += r.vy; r.vy *= 0.987f;
    if (r.mode == 0 || r.mode == 3) r.vx *= 0.992f;
    if (r.y <= r.ty) { fwBurst(r, scale); r.live = false; }
  }
  for (int i = 0; i < FW_NP; i++) if (fwP[i].live) {
    FwPart& p = fwP[i];
    p.px[2] = p.px[1]; p.py[2] = p.py[1]; p.px[1] = p.px[0]; p.py[1] = p.py[0]; p.px[0] = (int16_t)p.x; p.py[0] = (int16_t)p.y;
    if (!p.front && p.vy > 0.6f && !sleepMode && (esp_random() & 15) == 0 && !fwOverTile(p.x, p.y)) p.front = true;   // an ember out in a gap may fall in front of the next tile
    p.x += p.vx; p.y += p.vy; p.vx *= p.fric; p.vy = p.vy * p.fric + p.g;
    if (--p.life == 0 || p.y > 250 || p.x < -10 || p.x > 330) p.live = false;
  }
}
void fwDrawLayer(bool front) {
  for (int i = 0; i < FW_NR; i++) if (fwR[i].live && fwR[i].front == front) {
    FwRocket& r = fwR[i];
    for (int k = 0; k < r.nt; k++) {
      float f = (float)(r.nt - k) / (r.nt + 1);
      gfx.drawPixel(r.tx[k], r.tyy[k], fwCol(255, 190, 90, f));
      if (k % 2 == 0) gfx.drawPixel(r.tx[k] + ((esp_random() & 1) ? 1 : -1), r.tyy[k] + esp_random() % 3, fwCol(200, 140, 60, f));
    }
    gfx.fillRect((int)r.x, (int)r.y, 2, 2, fwCol(255, 250, 220, 1));
  }
  for (int i = 0; i < FW_NP; i++) if (fwP[i].live && fwP[i].front == front) {
    FwPart& p = fwP[i];
    float fade = min(1.0f, p.life / 18.0f);
    for (int k = 2; k >= 0; k--) gfx.drawPixel(p.px[k], p.py[k], fwCol(p.cr, p.cg, p.cb, fade * (3 - k) / 3.5f));
    if (fade > 0.6f) gfx.fillRect((int)p.x - 1, (int)p.y - 1, 4, 4, fwCol(p.cr, p.cg, p.cb, 0.1f));   // a faint glow around the bright sparks
    gfx.fillRect((int)p.x, (int)p.y, 2, 2, fwCol(p.cr, p.cg, p.cb, fade));
    (void)p.wide;
  }
}
uint16_t fwMarkRows(uint16_t m, int y0, int y1) {            // strips touched by rows y0..y1
  y0 = max(y0, 0); y1 = min(y1, 239);
  for (int s = y0 / FW_STRIP; s <= y1 / FW_STRIP; s++) m |= (1u << s);
  return m;
}
uint16_t fwDirtyMask() {
  uint16_t m = 0;
  for (int i = 0; i < FW_NR; i++) if (fwR[i].live) { m = fwMarkRows(m, (fwR[i].nt ? fwR[i].tyy[fwR[i].nt - 1] : (int)fwR[i].y) - 4, (int)fwR[i].y + 4); }
  for (int i = 0; i < FW_NP; i++) if (fwP[i].live) m = fwMarkRows(m, fwP[i].py[2] - 3, (int)fwP[i].y + 3);
  return m;
}
// overlay: countdown number with a ring (digit > 0), or HAPPY NEW YEAR (digit == -1)
void fwOverlay(int digit, float ph) {
  if (digit > 0) {
    int ring = 8 + (int)(ph * 60);
    gfx.drawCircle(160, 122, ring, fwCol(255, 215, 90, 1 - ph));
    char b[4]; snprintf(b, sizeof b, "%d", digit);
    useFree(&FreeSansBold24pt7b); gfx.setTextSize(2); gfx.setTextDatum(MC_DATUM);
    gfx.setTextColor(gfx.color565(120, 60, 10));
    for (int dx = -2; dx <= 2; dx += 2) for (int dy = -2; dy <= 2; dy += 2) if (dx || dy) gfx.drawString(b, 160 + dx, 122 + dy);
    gfx.setTextColor(gfx.color565(255, 240, 170)); gfx.drawString(b, 160, 122);
    gfx.setTextSize(1);
  } else if (digit == -1) {
    useFree(&FreeSansBold12pt7b); gfx.setTextDatum(MC_DATUM);
    const char* t[2] = {"HAPPY", fwJuly ? "4TH OF JULY" : "NEW YEAR"};
    for (int l = 0; l < 2; l++) {
      gfx.setTextColor(gfx.color565(120, 60, 10));
      for (int dx = -2; dx <= 2; dx += 2) for (int dy = -2; dy <= 2; dy += 2) if (dx || dy) gfx.drawString(t[l], 160 + dx, 100 + l * 26 + dy);
      gfx.setTextColor(gfx.color565(255, 240, 170)); gfx.drawString(t[l], 160, 100 + l * 26);
    }
  }
}
void fwStrip(int s, bool drawFx, int digit, float ph) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  if (sleepMode) gfx.fillRect(0, y0, 320, y1 - y0, P.bg);   // sleep mode: just the dark screen, the show plays on it
  else drawSceneRect(0, y0, 320, y1, 0);                   // background, clock and calendar strip (no weather or tiles yet)
  if (drawFx) fwDrawLayer(false);                          // behind the tiles and the weather card
  if (!sleepMode && !(WX >= 320 || ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  if (!sleepMode)
    for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(tx >= 320 || tx + TILE_W <= 0 || ty >= y1 || ty + th <= y0)) drawTile(i); }
  if (drawFx) fwDrawLayer(true);                           // in front of the tiles
  if (digit != 0) fwOverlay(digit, ph);
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}

bool fwRunning = false;
void runFireworks(bool countdown, bool july = false) {
  fwJuly = july;
  xmasNyeStarted();                                          // New Year's Eve: the December lights go off for good
  if (!countdown && (sleepMode || isDay)) return;            // the hourly show: night cycle only, never in sleep mode
  compSpr.setColorDepth(16);
  fwR = (FwRocket*)calloc(FW_NR, sizeof(FwRocket));
  fwP = (FwPart*)calloc(FW_NP, sizeof(FwPart));
  bool ok = fwR && fwP && compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("fireworks: start (%s), %s, free heap %u\n", countdown ? "countdown" : "hourly", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); free(fwR); free(fwP); fwR = nullptr; fwP = nullptr; return; }
  fwRunning = true;
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  bool aborted = false, startedAsleep = sleepMode;
  uint16_t prev = 1;                                         // redraw the top strip at once (the lights go off)
  uint32_t t0 = millis(), lastStep = t0, secMark = t0;
  int step = 0, lastSec = -1, finStep = -1;
  const int TOT_HOURLY = 170;
  while (true) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    if (!countdown) { lightTick(); if (sleepMode || isDay) { aborted = true; break; } }
    int sec = 0; bool newYear = false;                       // where we are in the countdown
    if (countdown) {
      tm n = nowTime(); sec = n.tm_sec; newYear = july ? (n.tm_hour == 22) : (n.tm_hour == 0);
      if (sec != lastSec) { lastSec = sec; secMark = now; }
      if (newYear && finStep < 0) finStep = step;
      if (now - t0 > 45000UL) break;                         // safety: never run longer than 45 s
    }
    int steps = min((int)((now - lastStep) / FW_STEP_MS), 3);
    for (int q = 0; q < steps; q++) {
      lastStep += FW_STEP_MS;
      if (!countdown) {
        if (step == 0 || step == 22 || step == 44) fwLaunch(step == 22, esp_random() % 2, 28, 80);
        if (step == 60) fwLaunch(true, 2, 70, 130);
        fwStep(0.85f, 28, 80);
      } else if (finStep < 0) {
        bool counting = sec >= 50;
        if (counting ? (step % 11 == 3) : (step % 17 == 5)) fwLaunch((esp_random() & 1) != 0, -1, 25, 125);
        fwStep(1.0f, 25, 125);
      } else {
        int t = step - finStep;
        if (t < 18 && t % 2 == 0) fwLaunch(((t / 2) & 1) == 0, -1, 25, 125);
        if (t % 4 == 0 && t < 110) fwLaunch((esp_random() & 1) != 0, -1, 25, 125);
        fwStep(1.0f, 25, 125);
      }
      step++;
    }
    int digit = 0; float ph = 0;
    if (countdown && !july && finStep < 0 && sec >= 50) { digit = 60 - sec; ph = min(1.0f, (now - secMark) / 1000.0f); }   // (the 4th of July has no number countdown)
    if (countdown && finStep >= 0 && step - finStep > 8) digit = -1;
    uint16_t cur = fwDirtyMask();
    uint16_t redraw = cur | prev;
    if (digit > 0) redraw = fwMarkRows(redraw, 122 - 70, 122 + 70);
    if (digit == -1) redraw = fwMarkRows(redraw, 80, 145);
    for (int s = 0; s < 10; s++) if (redraw & (1u << s)) fwStrip(s, true, digit, ph);
    prev = cur | ((digit > 0) ? fwMarkRows(0, 122 - 70, 122 + 70) : (digit == -1 ? fwMarkRows(0, 80, 145) : 0));
    if (!countdown && step >= TOT_HOURLY) break;
    if (countdown && finStep >= 0 && step - finStep > 170) break;
    while (millis() - now < 40) delay(2);                    // roughly 15 frames per second at most
  }
  for (int i = 0; i < FW_NR; i++) fwR[i].live = false;
  for (int i = 0; i < FW_NP; i++) fwP[i].live = false;
  if (startedAsleep || sleepMode) { compSpr.deleteSprite(); free(fwR); free(fwP); fwR = nullptr; fwP = nullptr; fwRunning = false; drawSleep(); }
  else {
    for (int s = 0; s < 10; s++) fwStrip(s, false, 0, 0);    // put the plain dashboard back (clock and all)
    compSpr.deleteSprite(); free(fwR); free(fwP); fwR = nullptr; fwP = nullptr; fwRunning = false;
  }
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}

// ---------------- December lights, and Christmas Day snow + the hourly snow show ----------------
// Blinking lights hang across the top of the screen from Dec 1 until the first New Year's Eve show (not in sleep mode).
// On Christmas Day the snow also sits on the tiles and the ground all day, and on the hour, every hour, the snow show plays:
// snowfall in front of and behind the tiles, gusts of wind with swirling ground snow, clumps sliding off the tiles,
// and a top hat tumbling by. A tap or sleep mode ends it.
int xmPhase = 0, xmFrame = 0; float xmGustX = -1000;         // lights: blink phase, show frame, and where the gust is (for the swinging bulbs)
int xmNyeDay = -2;                                           // the day the first New Year's Eve show started (saved, so a reboot doesn't bring the lights back)
const int XM_SIX = 7;                                        // snow surfaces: the six tiles + the weather card
int xmSx[XM_SIX], xmSy[XM_SIX], xmSw[XM_SIX];
uint8_t xmCap[XM_SIX][100], xmGnd[320];                      // snow height in quarter pixels
bool xmBuilt = false;
uint32_t xmSeed = 11;
float xmR() { xmSeed = xmSeed * 1664525u + 1013904223u; return (xmSeed >> 8) / 16777216.0f; }
float xmRs(float a, float b) { return a + (b - a) * xmR(); }
float xmNoise(float x, float sd) { return 0.5f + 0.5f * (sinf(x * 0.21f + sd) * 0.4f + sinf(x * 0.07f + sd * 2.3f) * 0.35f + sinf(x * 0.53f + sd * 5.1f) * 0.25f); }
const uint16_t XM_SNOW = ((244 & 0xF8) << 8) | ((248 & 0xFC) << 3) | (255 >> 3);
const uint16_t XM_SHADE = ((205 & 0xF8) << 8) | ((218 & 0xFC) << 3) | (238 >> 3);

bool xmLightsDate() {                                        // the date says the lights are on
  if (!timeValid()) return false;
  tm n = nowTime();
  if (n.tm_mon != 11) return false;
  if (n.tm_mday < 31) return true;
  if (xmNyeDay == -2) xmNyeDay = prefs.getInt("nyeY", -1);
  return xmNyeDay != n.tm_year * 400 + n.tm_yday;
}
bool xmSnowDate() { if (!timeValid()) return false; tm n = nowTime(); return n.tm_mon == 11 && n.tm_mday == 25; }
bool xmLightsOn() { return !sleepMode && xmLightsDate(); }
bool xmasSnow() { return !sleepMode && xmSnowDate(); }
void xmasNyeStarted() {                                      // called when a New Year's Eve show starts: the lights go off for good
  if (!timeValid()) return;
  tm n = nowTime();
  if (n.tm_mon != 11 || n.tm_mday != 31) return;
  int k = n.tm_year * 400 + n.tm_yday;
  if (xmNyeDay != k) { xmNyeDay = k; prefs.putInt("nyeY", k); }
}
void xmBuild() {                                             // the shape of the snow piles: the same every time
  xmSeed = 11;
  for (int s = 0; s < XM_SIX; s++) {
    int x, y, h;
    if (s < 6) { tileGeom(s, &x, &y, &h); xmSw[s] = TILE_W; } else { x = WX; y = ROW1_Y; xmSw[s] = WW; }
    xmSx[s] = x; xmSy[s] = y;
    float amt = xmRs(.45f, 1.35f), amp = xmRs(3, 6), sd = xmRs(0, 6.28f), tilt = xmRs(-1, 1);
    int nl = 1 + (int)(xmR() * 3); if (nl > 3) nl = 3;
    float lc[3], ls[3], la[3];
    for (int k = 0; k < nl; k++) { lc[k] = xmRs(x + 6, x + xmSw[s] - 6); ls[k] = xmRs(3, 11); la[k] = xmRs(.4f, 1.0f) * amp; }
    for (int i = 0; i < xmSw[s] && i < 100; i++) {
      float xx = x + i, u = (float)i / xmSw[s], taper = min(1.0f, min(u, 1 - u) * 7);
      float hh = amt * (1.0f + 2.8f * xmNoise(xx, sd)) + tilt * (u - .5f) * 3;
      for (int k = 0; k < nl; k++) { float d = (xx - lc[k]) / ls[k]; hh += la[k] * expf(-d * d); }
      hh = max(0.0f, hh * taper);
      xmCap[s][i] = (uint8_t)min(255.0f, hh * 4);
    }
  }
  for (int x = 0; x < 320; x++) xmGnd[x] = (uint8_t)((6.5f + 3.5f * (0.5f + 0.5f * (sinf(x * 0.028f + 1.7f) * 0.65f + sinf(x * 0.011f + 0.6f) * 0.35f))) * 4);
  xmBuilt = true;
}
void xmasSnowCap(int s) {                                    // snow piled on top of one tile (0-5) or the weather card (6)
  if (!xmasSnow()) return;
  if (!xmBuilt) xmBuild();
  int x = xmSx[s], y = xmSy[s];
  for (int i = 0; i < xmSw[s] && i < 100; i++) {
    float h = xmCap[s][i] / 4.0f;
    if (h > 0.4f) { int y0 = (int)(y - h + 1.5f); gfx.drawFastVLine(x + i, y0, y + 1 - y0 + 1, XM_SNOW); }
    if (h > 1.6f) gfx.drawPixel(x + i, y + 2, XM_SHADE);
  }
}
void xmasGround(float gx) {                                  // the snow along the bottom; a gust ripples it
  if (!xmBuilt) xmBuild();
  for (int x = 0; x < 320; x++) {
    float g = xmGnd[x] / 4.0f;
    if (gx > -999) { float d = (x - gx) / 34.0f; g += sinf((x - gx) * 0.3f) * expf(-d * d); }
    if (g > 0.4f) { int y0 = (int)(240 - g); gfx.drawFastVLine(x, y0, 240 - y0, XM_SNOW); }
    if (g > 2 && x % 2 == 0) gfx.drawPixel(x, (int)(240 - g + 2), XM_SHADE);
  }
}
uint16_t xmBlend(uint16_t bg, int r, int g, int b, float a) {   // mix a colour into a 565 background
  int br = ((bg >> 11) & 31) * 255 / 31, bgc = ((bg >> 5) & 63) * 255 / 63, bb = (bg & 31) * 255 / 31;
  return gfx.color565((uint8_t)(br + (r - br) * a), (uint8_t)(bgc + (g - bgc) * a), (uint8_t)(bb + (b - bb) * a));
}
void xmDrawLights() {                                        // the string of lights: wire, snow on it, blinking bulbs
  static const uint8_t LC[4][3] = {{255, 70, 70}, {80, 230, 120}, {255, 200, 70}, {90, 160, 255}};
  const int pins[5] = {0, 80, 160, 240, 320};
  bool snow = xmasSnow();
  int j = 0, px = 0; float py = 0; bool have = false;
  for (int a = 0; a < 4; a++) {
    for (int x = pins[a]; x <= pins[a + 1]; x += 3) {
      float u = (float)(x - pins[a]) / (pins[a + 1] - pins[a]);
      float y = 3 + 11 * 4 * u * (1 - u);
      if (have) gfx.drawLine(px, (int)py, x, (int)y, gfx.color565(30, 80, 45));
      if (snow && (x * 7) % 5 < 3) gfx.drawPixel(x, (int)y - 1, XM_SNOW);
      px = x; py = y; have = true;
    }
  }
  j = 0;
  for (int a = 0; a < 4; a++) {
    for (int x = pins[a]; x <= pins[a + 1]; x += 3, j++) {
      if (j % 4 != 1) continue;
      float u = (float)(x - pins[a]) / (pins[a + 1] - pins[a]);
      float y = 3 + 11 * 4 * u * (1 - u);
      float gi = 0, sw = 0;
      if (xmGustX > -999) { float d = (x - xmGustX) / 55.0f; gi = expf(-d * d); }
      sw = gi * 3.2f * sinf(xmFrame * 0.33f + j);              // bulbs swing as a gust passes
      int bx = (int)(x + sw), by = (int)y + 1;
      const uint8_t* c = LC[(j / 4) % 4];
      bool on = ((xmPhase + j / 4) % 2 == 0);
      uint16_t cd = on ? gfx.color565(c[0], c[1], c[2]) : gfx.color565(c[0] * 3 / 10, c[1] * 3 / 10, c[2] * 3 / 10);
      if (on) gfx.fillEllipse(bx, by + 3, 3, 4, xmBlend(P.bg, c[0], c[1], c[2], 0.2f));
      gfx.drawPixel(bx, by + 1, gfx.color565(25, 70, 40));
      gfx.fillRect(bx - 1, by + 2, 3, 3, cd);
      gfx.drawPixel(bx, by + 5, cd);
      if (on) gfx.drawPixel(bx - 1, by + 2, gfx.color565(255, 255, 255));
    }
  }
}
void xmLightsStrip() {                                       // redraw just the top strip (off-screen, so the blink doesn't flicker)
  compSpr.setColorDepth(16);
  if (compSpr.createSprite(320, 24) == nullptr) return;
  gfx.target(&compSpr, 0, 0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  drawSceneRect(0, 0, 320, 24);
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, 0);
  compSpr.deleteSprite();
}

// ----- the snow show -----
struct XmFlake { float x, y, vy, ph; uint8_t r; };
struct XmClump { float x, y, vy; uint8_t tile; bool live; };
struct XmPuff { float x, y, vx, vy; uint8_t life; };
struct XmSpeck { float x, y, drift, th, rad; uint8_t life; int8_t spin; int16_t tx[5], ty[5]; uint8_t nt; };
struct XmVort { float x, speed, a, b; int16_t life; int8_t dir; bool live; };
struct XmWorld { XmFlake back[55], front[40]; XmClump clump[6]; XmPuff puff[40]; XmSpeck speck[60]; XmVort vort[5]; };
XmWorld* xw = nullptr;
const int XM_TOTAL = 450;
const int XM_GUST[3][2] = {{60, 56}, {190, 60}, {330, 54}};
const int XM_CLUMP[5][3] = {{190, 0, 70}, {250, 4, 150}, {310, 2, 250}, {375, 1, 140}, {430, 5, 272}};   // frame, tile, x
float xmGnd1(float x) { int xi = ((int)x % 320 + 320) % 320; return xmGnd[xi] / 4.0f; }
float xmWfront(int f) { for (int i = 0; i < 3; i++) { int a = XM_GUST[i][0], d = XM_GUST[i][1]; if (f >= a && f <= a + d) return -50 + (f - a) * (420.0f / d); } return -1000; }
bool xmFrontHit(float x, float y) {                          // a front flake lands on a pile or the ground
  int xi = ((int)x % 320 + 320) % 320, topY = -1, first = -1;
  for (int s = 0; s < XM_SIX; s++) if (xi >= xmSx[s] && xi < xmSx[s] + xmSw[s]) { topY = xmSy[s]; if (first < 0) first = s; }
  if (topY >= 0) { float h = xmCap[first][xi - xmSx[first]] / 4.0f; if (topY - h - 2 <= y && y <= topY + 3) return true; }
  return y > 240 - xmGnd[xi] / 4.0f - 1;
}
void xmAddPuff(float x, float y, float vx, float vy, int life) {
  for (int i = 0; i < 40; i++) if (xw->puff[i].life == 0) { xw->puff[i] = {x, y, vx, vy, (uint8_t)life}; return; }
}
void xmAddSpeck(float x, float y, float drift, float rad, int life) {
  for (int i = 0; i < 60; i++) if (xw->speck[i].life == 0) {
    XmSpeck& q = xw->speck[i]; q.x = x; q.y = y; q.drift = drift; q.th = xmRs(0, 6.28f); q.rad = rad; q.life = life; q.spin = (esp_random() & 1) ? 1 : -1; q.nt = 0; return;
  }
}
// hat position for this frame: returns false when the hat is not on screen
bool xmHat(int f, float* hx, float* hb, float* ha) {
  int t = f - (XM_GUST[1][0] + 4);
  if (t < 0 || t > 66) return false;
  float ph = t * 0.30f;
  *hx = -18 + t * 5.0f;
  *hb = fabsf(sinf(ph)) * 15 * (t < 50 ? 0.9f : max(0.1f, (66 - t) / 16.0f));
  *ha = t * 0.55f;
  return true;
}
void xmWorldInit() {
  for (int i = 0; i < 55; i++) xw->back[i] = {xmRs(0, 320), xmRs(-120, 240), xmRs(.5f, 1.1f), xmRs(0, 6.28f), (uint8_t)((esp_random() % 3 == 2) ? 1 : 0)};
  for (int i = 0; i < 40; i++) xw->front[i] = {xmRs(0, 320), xmRs(-120, 240), xmRs(1.2f, 2.2f), xmRs(0, 6.28f), (uint8_t)((esp_random() % 4 == 3) ? 2 : 1)};
}
void xmStep(int f) {
  float gx = xmWfront(f);
  for (int i = 0; i < 55; i++) {
    XmFlake& q = xw->back[i]; q.y += q.vy; q.x += sinf(f * .12f + q.ph) * .35f;
    if (q.y > 240 - xmGnd1(q.x)) { q.y = xmRs(-30, -2); q.x = xmRs(0, 320); }
  }
  for (int i = 0; i < 40; i++) {
    XmFlake& q = xw->front[i]; q.y += q.vy; q.x += sinf(f * .15f + q.ph) * .5f;
    if (xmFrontHit(q.x, q.y)) { q.y = xmRs(-40, -2); q.x = xmRs(0, 320); }
  }
  for (int k = 0; k < 5; k++) if (XM_CLUMP[k][0] == f) {      // a clump slides off a tile
    for (int i = 0; i < 6; i++) if (!xw->clump[i].live) { int ti = XM_CLUMP[k][1], tx, ty, th; tileGeom(ti, &tx, &ty, &th); xw->clump[i] = {(float)XM_CLUMP[k][2], (float)ty - 3, 0.2f, (uint8_t)ti, true}; break; }
  }
  for (int i = 0; i < 6; i++) if (xw->clump[i].live) {
    XmClump& c = xw->clump[i]; c.vy += 0.2f; c.y += c.vy; c.x += sinf(f * 0.5f) * 0.15f;
    bool land = false;
    if (c.tile < 3 && c.y >= ROW3_Y - 2) land = true;
    if (c.tile >= 3 && c.y >= 240 - xmGnd1(c.x) - 1) land = true;
    if (land) { for (int k = 0; k < 9; k++) xmAddPuff(c.x + xmRs(-3, 3), c.y, xmRs(-1.3f, 1.3f), xmRs(-1.8f, -.3f), 8 + esp_random() % 7); c.live = false; }
  }
  for (int i = 0; i < 40; i++) if (xw->puff[i].life) { XmPuff& p = xw->puff[i]; p.x += p.vx; p.y += p.vy; p.vy += 0.08f; p.life--; }
  if (gx > -999) {
    for (int k = 0; k < 2; k++) { float xs = gx + xmRs(-40, 25); if (xs >= 0 && xs < 320) xmAddSpeck(xs, 240 - xmGnd1(xs) - xmRs(0, 2), xmRs(1.4f, 2.8f), xmRs(1.0f, 2.6f), 24 + esp_random() % 21); }
    if ((f - 1) % 11 == 0 && xmR() < 0.9f) {
      float vx0 = gx + xmRs(-25, 10);
      if (vx0 > -10 && vx0 < 300) for (int i = 0; i < 5; i++) if (!xw->vort[i].live) { xw->vort[i] = {vx0, xmRs(1.8f, 2.6f), xmRs(0, 6.28f), xmRs(0, 6.28f), (int16_t)(50 + esp_random() % 27), (int8_t)((esp_random() & 1) ? 1 : -1), true}; xw->vort[i].a = xmRs(0, 6.28f); break; }
    }
  }
  for (int i = 0; i < 5; i++) if (xw->vort[i].live) {
    XmVort& v = xw->vort[i]; v.x += v.speed; v.life--; v.a += 0.12f; v.b += 0.16f * v.dir;
    if (v.life <= 0 || v.x > 345) { v.live = false; continue; }
    if (xmR() < 0.6f) {                                      // specks peel off and blow away
      float gy = 240 - xmGnd1(min(max(v.x, 0.0f), 319.0f));
      xmAddSpeck(v.x + xmRs(-6, 6), gy - 10 + xmRs(-6, 6), xmRs(1.5f, 3.0f), xmRs(0.6f, 1.4f), 10 + esp_random() % 11);
    }
  }
  for (int i = 0; i < 60; i++) if (xw->speck[i].life) {
    XmSpeck& q = xw->speck[i];
    for (int k = 4; k > 0; k--) { q.tx[k] = q.tx[k - 1]; q.ty[k] = q.ty[k - 1]; }
    q.tx[0] = (int16_t)q.x; q.ty[0] = (int16_t)q.y; if (q.nt < 5) q.nt++;
    q.th += 0.42f * q.spin; q.life--;
    q.x += q.drift + q.rad * cosf(q.th) * 0.7f;
    q.y += q.rad * sinf(q.th) * 0.7f - 0.07f;
    float fl = 240 - xmGnd1(min(max(q.x, 0.0f), 319.0f));
    if (q.y > fl - 0.5f) q.y = fl - 0.5f;
    if (q.x > 332) q.life = 0;
  }
  float hx, hb, ha;
  if (xmHat(f, &hx, &hb, &ha) && hb < 2.0f && xmR() < 0.9f) {
    float gy = 240 - xmGnd1(min(max(hx, 0.0f), 319.0f));
    for (int k = 0; k < 2; k++) xmAddPuff(hx + xmRs(-6, 6), gy - 1, xmRs(0.5f, 2.5f), xmRs(-1.6f, -.3f), 8 + esp_random() % 7);
  }
}
uint16_t xmMarkRows(uint16_t m, int y0, int y1) {
  y0 = max(y0, 0); y1 = min(y1, 239);
  for (int s = y0 / FW_STRIP; s <= y1 / FW_STRIP && y0 <= y1; s++) m |= (1u << s);
  return m;
}
uint16_t xmDirty(int f, bool gust) {
  uint16_t m = 0;
  for (int i = 0; i < 55; i++) m = xmMarkRows(m, (int)xw->back[i].y - 2, (int)xw->back[i].y + 2);
  for (int i = 0; i < 40; i++) m = xmMarkRows(m, (int)xw->front[i].y - 3, (int)xw->front[i].y + 3);
  for (int i = 0; i < 6; i++) if (xw->clump[i].live) m = xmMarkRows(m, (int)xw->clump[i].y - 9, (int)xw->clump[i].y + 3);
  for (int i = 0; i < 40; i++) if (xw->puff[i].life) m = xmMarkRows(m, (int)xw->puff[i].y - 2, (int)xw->puff[i].y + 2);
  for (int i = 0; i < 60; i++) if (xw->speck[i].life) { XmSpeck& q = xw->speck[i]; m = xmMarkRows(m, min((int)q.y, q.nt ? (int)q.ty[q.nt - 1] : (int)q.y) - 2, max((int)q.y, q.nt ? (int)q.ty[q.nt - 1] : (int)q.y) + 2); }
  for (int i = 0; i < 5; i++) if (xw->vort[i].live) m = xmMarkRows(m, 195, 239);
  float hx, hb, ha;
  if (xmHat(f, &hx, &hb, &ha)) m = xmMarkRows(m, 190, 239);
  if (gust) { m = xmMarkRows(m, 0, 23); m = xmMarkRows(m, 215, 239); }   // swinging bulbs, rippling ground
  return m;
}
void xmDrawFlakes(XmFlake* a, int n, uint16_t col, int y0, int y1) {
  for (int i = 0; i < n; i++) {
    int y = (int)a[i].y, x = (int)a[i].x;
    if (y < y0 - 3 || y > y1 + 3) continue;
    if (a[i].r == 0) gfx.drawPixel(x, y, col); else gfx.fillCircle(x, y, a[i].r, col);
  }
}
void xmDrawVort(const XmVort& v, int idx, int f) {           // a loose swirl of snow like a cinnamon roll, ragged and lumpy
  int age = 76 - v.life; float grow = min(1.0f, age / 14.0f), fade = min(1.0f, v.life / 16.0f);
  float gy = 240 - xmGnd1(min(max(v.x, 0.0f), 319.0f));
  float cy = gy - 10 - 2.5f * sinf(v.a);
  float seed = v.a * 3.7f, sy = 0.75f + 0.3f * sinf(v.a * 0.8f + seed);
  uint32_t sv = xmSeed; xmSeed = (uint32_t)(f * 7919 + idx * 104729 + 1);   // same randomness in every strip, so the swirl doesn't tear
  float lastx = 0, lasty = 0; bool any = false;
  for (float t = 0; t < 10.5f * grow + 1; t += 0.2f) {
    float r = (0.7f + t * 0.95f * grow) * (1 + 0.2f * sinf(t * 1.9f + v.a * 1.3f + seed) + 0.12f * sinf(t * 3.4f - v.a * 1.9f));
    float ang = t * v.dir + v.b + 0.25f * sinf(t * 1.3f + v.a * 0.9f);
    float px = v.x + r * cosf(ang) - t * 0.55f * grow;
    float py = cy + r * sinf(ang) * sy + 0.35f * (t - 5) * sinf(v.a * 0.6f + seed);
    lastx = px; lasty = py; any = true;
    if (xmR() < 0.08f + 0.2f * (t / 12.0f)) continue;
    float br = 1 - t / 12.0f, bf = br * fade;
    uint16_t c = bf > 0.55f ? gfx.color565(255, 255, 255) : (bf > 0.2f ? XM_SHADE : gfx.color565(120, 135, 165));
    float j = (0.3f + t / 10.0f);
    int jx = (int)(px + xmRs(-0.8f, 0.8f) * j), jy = (int)(py + xmRs(-0.8f, 0.8f) * j);
    gfx.drawPixel(jx, jy, c);
    if (br > 0.55f && xmR() < 0.7f) gfx.drawPixel(jx + 1, jy, c);
  }
  (void)any; (void)lastx; (void)lasty;
  xmSeed = sv;
}
void xmStrip(int s, int f, TFT_eSprite& hat) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  drawSceneRect(0, y0, 320, y1, 0);                          // background, clock, calendar strip
  xmDrawFlakes(xw->back, 55, gfx.color565(150, 165, 195), y0, y1);   // snow behind the tiles
  if (!(WX >= 320 || ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty - 12 >= y1 || ty + th + 2 <= y0)) drawTile(i); }   // (12 rows above the tile: the snow pile on top of it)
  xmDrawFlakes(xw->front, 40, gfx.color565(250, 252, 255), y0, y1);  // snow in front
  for (int i = 0; i < 6; i++) if (xw->clump[i].live) {
    XmClump& c = xw->clump[i]; gfx.fillCircle((int)c.x, (int)c.y, 3, XM_SNOW);
    gfx.drawPixel((int)c.x + 1, (int)c.y - 4, XM_SNOW); gfx.drawPixel((int)c.x - 2, (int)c.y - 6, XM_SNOW);
  }
  for (int i = 0; i < 40; i++) if (xw->puff[i].life) gfx.drawPixel((int)xw->puff[i].x, (int)xw->puff[i].y, xw->puff[i].life > 4 ? XM_SNOW : XM_SHADE);
  for (int i = 0; i < 60; i++) if (xw->speck[i].life) {
    XmSpeck& q = xw->speck[i];
    for (int k = 0; k < q.nt; k++) gfx.drawPixel(q.tx[k], q.ty[k], k < q.nt - 2 ? XM_SHADE : XM_SNOW);
    gfx.drawPixel((int)q.x, (int)q.y, gfx.color565(255, 255, 255));
  }
  for (int i = 0; i < 5; i++) if (xw->vort[i].live && y1 > 190) xmDrawVort(xw->vort[i], i, f);
  if (y1 > 224) xmasGround(xmGustX);
  float hx, hb, ha;
  if (xmHat(f, &hx, &hb, &ha) && y1 > 185) {
    float gy = 240 - xmGnd1(min(max(hx, 0.0f), 319.0f));
    float hy = gy - 12 - hb;
    compSpr.setPivot((int)hx, (int)hy - y0);
    hat.pushRotated(&compSpr, (int)(ha * 57.2958f) % 360, 0x0001);
  }
  if (y0 < 24 && xmLightsOn()) xmDrawLights();
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
bool xmRunning = false;
void runChristmas() {
  if (sleepMode || !xmSnowDate()) return;
  if (!xmBuilt) xmBuild();
  compSpr.setColorDepth(16);
  xw = (XmWorld*)calloc(1, sizeof(XmWorld));
  TFT_eSprite hat = TFT_eSprite(&tft);
  hat.setColorDepth(16);
  bool ok = xw && compSpr.createSprite(320, FW_STRIP) != nullptr && hat.createSprite(24, 24) != nullptr;
  Serial.printf("christmas: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); hat.deleteSprite(); free(xw); xw = nullptr; return; }
  hat.fillSprite(0x0001); hat.setPivot(12, 12);               // the top hat: brim, crown, red band
  hat.fillEllipse(12, 17, 10, 3, gfx.color565(60, 62, 78)); hat.drawEllipse(12, 17, 10, 3, gfx.color565(120, 125, 150));
  hat.fillRect(6, 4, 13, 13, gfx.color565(52, 54, 68)); hat.drawRect(6, 4, 13, 13, gfx.color565(120, 125, 150));
  hat.fillEllipse(12, 4, 6, 2, gfx.color565(80, 84, 102)); hat.drawEllipse(12, 4, 6, 2, gfx.color565(130, 135, 160));
  hat.fillRect(6, 11, 13, 4, gfx.color565(200, 40, 50)); hat.fillRect(7, 5, 2, 9, gfx.color565(70, 70, 84)); hat.drawPixel(15, 12, gfx.color565(240, 200, 60));
  xmRunning = true;
  xmWorldInit();
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  bool aborted = false;
  uint16_t prev = 0;
  uint32_t lastStep = millis();
  int f = 0, lastPhase = -1;
  while (f < XM_TOTAL) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int steps = min((int)((now - lastStep) / FW_STEP_MS), 3);
    for (int q = 0; q < steps && f < XM_TOTAL; q++) { lastStep += FW_STEP_MS; xmStep(f); f++; }
    xmFrame = f; xmGustX = xmWfront(f); xmPhase = f / 5;
    bool gust = xmGustX > -999;
    uint16_t cur = xmDirty(f, gust);
    uint16_t redraw = cur | prev;
    if (xmPhase != lastPhase) { lastPhase = xmPhase; redraw |= 1; }   // the bulbs blinked
    for (int s = 0; s < 10; s++) if (redraw & (1u << s)) xmStrip(s, f, hat);
    prev = cur;
    while (millis() - now < 40) delay(2);
  }
  xmGustX = -1000;
  xmRunning = false;
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back: tiles with snow caps, ground snow and lights
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite(); hat.deleteSprite(); free(xw); xw = nullptr;
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}

// ---------------- New Year's Day: sunrise glow + the year flips over ----------------
// On Jan 1 on the hour (from 1 AM; midnight already had the finale). A warm sunrise glow rises behind the tiles, the old year
// fades in, its last digit rolls over to the new year with a shine and sparkles, then it fades and the glow settles.
// Plays day or night (the glow is a little softer on the light day look), never in sleep mode. A tap ends it.
const int NY_TOTAL = 330;
struct NySpark { float x, y, vx, vy; uint8_t life; };
NySpark* nyS = nullptr;
float nyStarX[24], nyStarY[24], nyStarP[24];
float nyGlowT(int f) { float t = min(1.0f, f / 150.0f); t = t * t * (3 - 2 * t); if (f > 290) t *= (1 - 0.35f * (f - 290) / 40.0f); return t; }
float nyYearA(int f) { return min(1.0f, max(0.0f, (f - 90) / 25.0f)) * (1 - min(1.0f, max(0.0f, (f - 262) / 28.0f))); }
void nyGlow(float t, int y0, int y1) {                       // the sun's glow: nested ellipses from the horizon, violet at the edge to orange in the middle
  if (t <= 0.02f) return;
  const int N = 16;
  float sy = 270 - t * 70, rmax = 140 + 60 * t, st = (isDay ? 0.55f : 0.9f) * t;
  for (int k = 0; k < N; k++) {
    float r = rmax * (N - k) / N, mid = r - rmax / (2.0f * N);
    float g = powf(max(0.0f, 1 - mid / rmax), 1.6f) * st;
    if (sy - r > y1 || sy + r < y0) continue;
    float m = 1 - mid / rmax;
    int cr = 200 + (int)(55 * m), cg = 70 + (int)(80 * m), cb = 120 - (int)(60 * m);
    gfx.fillEllipse(160, (int)sy, (int)(r * 1.25f), (int)r, xmBlend(P.bg, cr, cg, cb, g));
  }
}
void nyYear(int f, float A) {                                // the year in big gold digits, last digit rolling
  useFree(&FreeSansBold24pt7b); gfx.setTextSize(2); gfx.setTextDatum(MC_DATUM);
  int dw = gfx.textWidth("0") + 4, x0 = 160 - (dw * 4) / 2 + dw / 2, cy = 118;
  uint16_t gold = xmBlend(P.panel, 255, 214, 90, A), edge = xmBlend(P.panel, 20, 14, 30, A);
  auto put = [&](const char* s, int x, int y, uint16_t c) {
    gfx.setTextColor(edge);
    for (int dx = -2; dx <= 2; dx += 2) for (int dy = -2; dy <= 2; dy += 2) if (dx || dy) gfx.drawString(s, x + dx, y + dy);
    gfx.setTextColor(c); gfx.drawString(s, x, y);
  };
  const char* d3[3] = {"2", "0", "2"};
  for (int i = 0; i < 3; i++) put(d3[i], x0 + i * dw, cy, gold);
  float r = min(1.0f, max(0.0f, (f - 150) / 24.0f)), e = r * r * (3 - 2 * r);
  int x3 = x0 + 3 * dw, H = 120, WH = 108;                   // the big digits are about 78 rows tall: the window is taller than that, and the digits roll a full window apart
  int vy = cy - WH / 2 - gfx.oy;                                 // the last digit's window in this strip (it may not reach this strip at all)
  if (vy < FW_STRIP && vy + WH > 0) {
    int cl = max(vy, 0), ch = min(vy + WH, FW_STRIP);
    compSpr.setViewport(x3 - dw / 2, cl, dw, ch - cl, false);   // only the last digit's slot, so the old and new digits roll through a window
    if (e < 1) put("6", x3, cy - (int)(e * H), gold);
    if (e > 0) put("7", x3, cy + H - (int)(e * H), gold);
    compSpr.resetViewport();
  }
  if (f >= 178 && f <= 212 && vy < FW_STRIP && vy + WH > 0) {                                // a shine slides across the new year
    int cx = 40 + (int)((f - 178) / 34.0f * 240);
    int sl = max(vy, 0), sh = min(vy + WH, FW_STRIP);
    compSpr.setViewport(cx - 8, sl, 18, sh - sl, false);
    uint16_t white = xmBlend(P.panel, 255, 252, 235, A);
    for (int i = 0; i < 3; i++) put("2", x0 + i * dw, cy, white);
    put("7", x3, cy, white);
    compSpr.resetViewport();
  }
  gfx.setTextSize(1);
}
void nyStrip(int s, int f) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  float t = nyGlowT(f), A = nyYearA(f);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  gfx.fillRect(0, y0, 320, y1 - y0, P.bg);
  nyGlow(t, y0, y1);
  int fq = (f / 3) * 3;                                      // twinkles change every third step
  for (int i = 0; i < 24; i++) {
    if (nyStarY[i] < y0 - 2 || nyStarY[i] > y1 + 2 || fwOverTile(nyStarX[i], nyStarY[i])) continue;
    float k = max(0.0f, sinf(fq * 0.18f + nyStarP[i])) * t;
    if (k > 0.2f) { uint16_t c = xmBlend(P.bg, 255, 235, 170, k); int x = (int)nyStarX[i], y = (int)nyStarY[i]; gfx.drawFastHLine(x - 2, y, 5, c); gfx.drawFastVLine(x, y - 2, 5, c); }
  }
  drawSceneRect(0, y0, 320, y1, 16);                         // clock and calendar strip (the glow stays behind them)
  if (!(ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty >= y1 || ty + th + 2 <= y0)) drawTile(i); }
  if (t > 0.25f) for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (ty + th >= y0 && ty + th < y1) gfx.drawFastHLine(tx + 6, ty + th, TILE_W - 12, xmBlend(P.bg, 255, 170, 90, min(1.0f, t * 1.2f))); }   // warm light on the tile edges
  if (A > 0) nyYear(f, A);
  for (int i = 0; i < 60; i++) if (nyS[i].life) {
    float k = min(1.0f, nyS[i].life / 12.0f); uint16_t c = xmBlend(P.panel, 255, 235, 160, k); int x = (int)nyS[i].x, y = (int)nyS[i].y;
    gfx.drawFastHLine(x - 2, y, 5, c); gfx.drawFastVLine(x, y - 2, 5, c);
  }
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
bool nyRunning = false;
void runNewYearDay() {
  if (sleepMode) return;
  compSpr.setColorDepth(16);
  nyS = (NySpark*)calloc(60, sizeof(NySpark));
  bool ok = nyS && compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("new year's day: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); free(nyS); nyS = nullptr; return; }
  nyRunning = true;
  xmSeed = 77;
  for (int i = 0; i < 24; i++) { nyStarX[i] = xmRs(0, 320); nyStarY[i] = xmRs(0, 240); nyStarP[i] = xmRs(0, 6.28f); }
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  bool aborted = false;
  uint32_t lastStep = millis();
  int f = 0, lastKey = -1;
  while (f < NY_TOTAL) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int steps = min((int)((now - lastStep) / FW_STEP_MS), 3);
    for (int q = 0; q < steps && f < NY_TOTAL; q++) {
      lastStep += FW_STEP_MS;
      if (f == 176) for (int i = 0; i < 36; i++) { float a = xmRs(0, 6.28f), sp = xmRs(.8f, 3.2f); for (int k = 0; k < 60; k++) if (!nyS[k].life) { nyS[k] = {160 + 30 + xmRs(-8, 8), 122, cosf(a) * sp, sinf(a) * sp, (uint8_t)(20 + esp_random() % 21)}; break; } }
      if (f >= 178 && f <= 208 && f % 2 == 0) for (int i = 0; i < 2; i++) for (int k = 0; k < 60; k++) if (!nyS[k].life) { nyS[k] = {xmRs(60, 260), xmRs(84, 152), xmRs(-.3f, .3f), xmRs(-.5f, .2f), (uint8_t)(12 + esp_random() % 11)}; break; }
      for (int k = 0; k < 60; k++) if (nyS[k].life) { nyS[k].x += nyS[k].vx; nyS[k].y += nyS[k].vy; nyS[k].life--; }
      f++;
    }
    int key = (int)(nyGlowT(f) * 48) * 1000 + f / 3;          // the glow and twinkles move every third step
    uint16_t redraw = 0;
    if (key != lastKey && (f % 3 == 0 || lastKey < 0)) { redraw = 0x3FF; lastKey = key; }
    if (nyYearA(f) > 0 || f < 300) { bool any = nyYearA(f) > 0; if (any) for (int s = 2; s <= 7; s++) redraw |= (1u << s); }
    for (int s = 0; s < 10; s++) if (redraw & (1u << s)) nyStrip(s, f);
    while (millis() - now < 40) delay(2);
  }
  nyRunning = false;
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite(); free(nyS); nyS = nullptr;
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}

// ---------------- Veterans Day: ribbons of red, white and blue light, then THANK YOU VETERANS ----------------
// On Nov 11 at 8 AM, noon, 4 PM and 8 PM (day or night, not in sleep mode). Three soft ribbons of light flow slowly across the
// screen, behind the tiles and washing faintly over them, then "THANK YOU VETERANS" fades in, holds, and everything fades away.
// A tap or sleep mode ends it.
const int VT_TOTAL = 380;
const uint8_t VT_RGB[3][3] = {{225, 45, 65}, {245, 245, 255}, {70, 110, 235}};
const int VT_BASE[3] = {62, 120, 178};
int16_t vtY[3][320];                                         // where each ribbon's centre is, per column
uint8_t vtLut[61], vtLv[61];                                 // soft edge profile, and this frame's brightness level per row distance
uint16_t vtBehind[3][32];                                    // ribbon colour mixed into the background, 32 levels
void vtFrameSetup(int f, float A) {
  for (int d = 0; d <= 60; d++) { float v = expf(-(d / 17.0f) * (d / 17.0f)); vtLut[d] = (uint8_t)(v * 255); vtLv[d] = (uint8_t)(v * A * 31 + 0.5f); }
  for (int i = 0; i < 3; i++) {
    for (int lv = 0; lv < 32; lv++) vtBehind[i][lv] = xmBlend(P.bg, VT_RGB[i][0], VT_RGB[i][1], VT_RGB[i][2], 0.8f * lv / 31.0f);
    float drift = 10 * sinf(f * 0.021f + i * 0.6f);
    for (int x = 0; x < 320; x++)
      vtY[i][x] = (int16_t)(VT_BASE[i] + 16 * sinf(x * 0.021f - f * 0.05f + i * 0.35f) + 7 * sinf(x * 0.05f + f * 0.03f + i) + drift);
  }
}
void vtStrip(int s, int f, float A, float ta) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  gfx.fillRect(0, y0, 320, y1 - y0, P.bg);
  for (int x = 0; x < 320; x++)                              // the ribbons glow on the background, behind everything
    for (int i = 0; i < 3; i++) {
      int yc = vtY[i][x], ya = max(y0, yc - 60), yb = min(y1 - 1, yc + 60);
      for (int y = ya; y <= yb; y++) { int lv = vtLv[abs(y - yc)]; if (lv) compSpr.drawPixel(x, y - y0, vtBehind[i][lv]); }
    }
  drawSceneRect(0, y0, 320, y1, 16);                         // clock and calendar strip
  if (!(ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty >= y1 || ty + th + 2 <= y0)) drawTile(i); }
  for (int x = 0; x < 320; x++)                              // a faint wash of the same light over everything, so the colours sweep across the tiles too
    for (int i = 0; i < 3; i++) {
      int yc = vtY[i][x], ya = max(y0, yc - 30), yb = min(y1 - 1, yc + 30);
      for (int y = ya; y <= yb; y++) {
        int lv = vtLv[abs(y - yc)]; if (lv < 10) continue;
        float fac = lv / 31.0f * 0.16f;
        uint16_t px = compSpr.readPixel(x, y - y0);
        int r = ((px >> 11) & 31) + (int)(VT_RGB[i][0] / 8.0f * fac), g = ((px >> 5) & 63) + (int)(VT_RGB[i][1] / 4.0f * fac), b = (px & 31) + (int)(VT_RGB[i][2] / 8.0f * fac);
        compSpr.drawPixel(x, y - y0, ((min(r, 31)) << 11) | ((min(g, 63)) << 5) | min(b, 31));
      }
    }
  if (ta > 0) {                                              // the message: gold letters with a dark edge, no panel
    useFree(&FreeSansBold18pt7b); gfx.setTextDatum(MC_DATUM);
    uint16_t gold = xmBlend(P.panel, 255, 230, 150, ta), edge = xmBlend(P.panel, 20, 14, 30, ta);
    const char* t[2] = {"THANK YOU", "VETERANS"};
    for (int l = 0; l < 2; l++) {
      int cy = 104 + l * 32;
      gfx.setTextColor(edge);
      for (int dx = -2; dx <= 2; dx += 2) for (int dy = -2; dy <= 2; dy += 2) if (dx || dy) gfx.drawString(t[l], 160 + dx, cy + dy);
      gfx.setTextColor(gold); gfx.drawString(t[l], 160, cy);
    }
  }
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
void runVeterans() {
  if (sleepMode) return;
  compSpr.setColorDepth(16);
  bool ok = compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("veterans day: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); return; }
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  bool aborted = false;
  uint32_t t0 = millis();
  while (true) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int f = (int)((now - t0) / FW_STEP_MS);                  // time-based, so a slow redraw only costs smoothness, not length
    if (f >= VT_TOTAL) break;
    float A = min(1.0f, f / 45.0f) * (1 - min(1.0f, max(0.0f, (f - 335) / 45.0f)));
    float u = min(1.0f, max(0.0f, (f - 210) / 35.0f)) * (1 - min(1.0f, max(0.0f, (f - 335) / 35.0f)));
    vtFrameSetup(f, A);
    for (int s = 0; s < 10; s++) vtStrip(s, f, A, u);
  }
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite();
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}


// ---------------- Christmas Eve: Santa's sleigh crosses the moon (night cycle, on the hour, not in sleep mode, ends at midnight) ----------------
// A flat near-black silhouette (5 reindeer, sleigh, Santa, sack) stored as 7 gallop poses of 8-bit coverage; it is scaled, tilted and
// squeezed on the fly so it shrinks, tips up and turns toward the moon as it crosses it. The December lights stay on the whole time.
const uint8_t EV_W = 58, EV_H = 20;
const uint8_t EV_MASK[7][1160] PROGMEM = {
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,7,6,77,22,0,1,0,0,2,0,0,0,0,1,0,33,17,0,1,0,0,1,0,0,0,0,3,3,59,11,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,1,11,52,112,41,1,1,1,5,19,59,0,1,0,7,19,91,63,1,1,0,0,5,43,4,1,0,14,36,117,33,1,2,9,175,255,255,255,255,183,9,1,4,1,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,11,198,80,2,4,1,0,21,64,108,11,1,1,1,101,113,32,5,1,0,16,30,116,18,1,1,16,170,68,13,4,0,147,255,250,251,253,251,255,135,7,166,209,62,0,2,0,0,1,2,0,0,0,0,0,0,0,3,2,170,198,5,4,3,0,65,177,16,7,1,3,1,172,181,0,5,1,0,26,145,62,17,1,2,8,211,146,0,4,32,248,252,254,255,255,254,252,245,28,54,245,223,26,5,24,53,0,0,0,0,0,0,2,4,4,6,0,174,255,134,0,5,0,45,247,66,0,5,5,1,83,255,103,0,5,1,28,239,78,0,7,5,0,167,255,82,0,71,255,254,255,255,255,255,251,255,80,71,254,255,113,0,177,143,15,46,0,1,2,3,0,0,0,0,67,255,255,255,140,3,4,20,241,241,22,0,0,0,200,255,255,79,3,5,0,193,243,29,0,0,51,253,255,255,142,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,52,125,136,100,220,255,130,75,76,0,0,144,255,255,202,47,8,102,255,244,204,194,5,0,60,252,255,196,74,47,200,255,179,173,214,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,11,7,140,189,250,255,255,255,255,141,4,61,86,95,106,248,255,251,255,254,223,251,232,76,35,78,72,60,208,255,252,255,255,253,255,172,0,13,49,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,31,35,86,184,255,255,253,255,208,140,169,255,255,255,255,255,227,255,251,252,255,255,164,70,207,249,247,234,255,250,254,254,249,255,218,12,2,3,2,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,2,0,102,224,207,237,227,145,147,249,255,252,243,255,121,96,255,255,255,255,150,166,254,255,254,251,255,203,125,255,250,255,230,50,0,3,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,8,1,49,195,122,0,93,75,116,47,171,241,251,243,189,32,153,109,175,101,203,158,0,158,247,255,248,231,40,110,198,59,79,170,0,3,0,0,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,89,51,0,57,48,104,0,7,0,12,170,205,42,39,56,152,157,33,8,68,0,123,77,177,85,105,130,136,177,35,19,99,50,2,151,8,0,0,0,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,33,1,0,0,8,0,0,2,0,118,46,0,0,0,98,124,0,3,0,19,53,9,120,0,30,99,90,42,123,1,20,19,0,24,3,0,0,0,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,2,2,1,0,0,0,0,1,24,0,2,2,2,12,7,1,1,2,0,0,2,0,1,2,60,43,0,52,10,0,0,1,0,0,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,2,0,2,0,0,0,0,1,0,0,1,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,2,2,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,7,6,77,22,0,1,0,0,2,0,0,0,0,3,2,47,29,0,1,0,0,1,0,0,0,0,3,3,59,11,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,1,11,52,112,41,1,1,1,5,19,59,0,1,0,6,27,100,66,2,1,0,0,5,43,4,1,0,14,36,117,33,1,2,9,175,255,255,255,255,183,9,1,2,1,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,11,198,80,2,4,1,0,21,64,108,11,1,2,0,136,118,14,5,1,0,16,30,116,18,1,1,16,170,68,13,4,0,147,255,250,251,253,251,255,137,3,156,209,62,0,2,0,0,1,2,0,0,0,0,0,0,0,3,2,170,198,5,4,3,0,65,177,16,7,1,3,1,147,209,1,4,2,0,26,145,62,17,1,2,8,211,146,0,4,32,248,252,254,255,255,254,252,245,25,54,245,223,26,5,24,53,0,0,0,0,0,0,2,4,4,6,0,174,255,134,0,5,0,45,247,66,0,6,6,0,97,255,143,0,4,1,28,239,78,0,7,5,0,167,255,82,0,71,255,254,255,255,255,255,251,255,80,70,254,255,113,0,177,143,15,46,0,1,2,3,0,0,0,0,67,255,255,255,140,3,4,20,241,241,22,0,0,6,225,255,255,134,5,5,0,193,243,29,0,0,51,253,255,255,142,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,52,125,136,100,220,255,130,75,76,0,0,144,255,255,201,84,48,146,255,211,145,156,4,0,60,252,255,196,74,47,200,255,179,173,214,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,11,7,140,189,250,255,255,255,255,141,4,61,86,95,106,248,255,253,255,255,255,255,213,46,24,59,71,60,209,255,250,255,255,254,255,172,0,13,49,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,30,35,85,183,255,255,252,255,206,140,169,255,255,255,255,255,200,254,255,250,251,249,123,78,210,253,247,234,255,245,255,253,250,253,217,12,2,3,2,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,2,0,96,251,208,242,208,154,146,249,255,251,246,255,119,54,255,245,255,255,123,162,252,255,253,251,255,205,178,232,255,254,255,52,0,3,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,7,1,35,145,128,55,144,4,122,62,147,230,252,224,229,9,163,190,31,50,126,144,0,174,245,255,253,222,161,99,69,131,103,192,82,0,3,0,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,89,52,0,105,37,39,118,66,0,0,154,184,44,39,140,62,144,130,10,0,0,0,125,111,86,139,109,108,191,139,0,12,118,114,22,134,20,1,1,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,33,1,9,0,3,4,0,1,14,70,90,55,0,28,0,108,78,0,5,4,1,64,124,0,58,14,52,75,95,38,0,31,27,0,24,12,0,0,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,2,0,1,0,0,1,0,0,0,17,15,2,0,2,7,17,1,1,1,0,32,24,2,0,0,44,21,10,16,0,0,0,1,0,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,0,0,0,0,0,0,0,2,0,0,0,1,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,1,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,1,1,0,0,0,0,1,1,0,0,0,2,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,7,6,77,22,0,1,0,0,6,4,1,0,0,3,2,47,29,0,1,0,0,1,0,0,0,0,0,1,39,7,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,1,11,52,112,41,1,1,1,11,25,80,1,1,0,6,27,100,66,2,1,0,0,5,43,4,1,0,14,23,112,29,0,2,9,175,255,255,255,255,183,9,2,2,1,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,11,198,80,2,4,1,0,24,86,95,13,1,2,0,136,118,14,5,1,0,16,30,116,18,1,1,14,130,82,23,3,0,147,255,250,251,253,251,255,137,1,149,209,61,0,2,0,0,1,2,0,0,0,0,0,0,0,3,2,170,198,5,4,4,0,77,206,1,4,1,3,1,147,209,1,4,2,0,26,145,62,17,2,1,13,227,108,0,5,32,248,252,254,255,255,254,252,246,24,55,245,223,26,5,24,53,0,0,0,0,0,0,2,4,4,6,0,174,255,134,0,5,1,24,244,114,0,6,6,0,97,255,143,0,4,1,28,239,78,0,5,4,0,157,248,47,0,71,255,254,255,255,255,255,251,255,81,70,254,255,113,0,177,143,15,46,0,1,2,3,0,0,0,0,67,255,255,255,140,4,3,43,246,255,55,0,0,6,225,255,255,134,5,5,0,193,243,29,0,0,28,240,255,224,91,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,52,125,136,100,220,255,127,71,76,0,0,175,254,252,236,100,48,146,255,211,145,156,4,0,60,252,255,195,37,7,166,255,223,222,233,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,11,7,140,187,250,255,255,255,255,147,19,91,132,131,145,255,255,253,255,255,255,255,213,46,24,59,71,60,208,255,251,255,249,221,255,211,20,31,82,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,30,35,84,192,255,255,253,252,216,194,222,255,255,255,255,243,193,255,255,250,255,240,123,78,210,253,247,234,255,249,255,250,252,255,242,38,0,4,6,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,1,0,38,230,210,238,248,70,94,219,255,255,243,255,74,24,249,242,255,248,176,159,255,255,253,251,255,205,187,253,255,255,255,86,0,4,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,6,2,3,70,216,8,122,96,111,0,169,213,213,202,189,52,146,181,26,95,133,120,59,123,255,255,255,222,150,112,147,139,107,227,101,0,3,0,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,89,49,0,0,98,71,7,110,0,1,89,106,86,65,90,4,175,103,117,0,4,19,8,140,211,115,84,95,177,158,0,49,34,33,104,114,57,0,2,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,33,1,1,7,0,0,7,1,14,112,0,89,94,26,0,29,42,25,5,0,0,0,101,123,0,0,0,76,107,0,0,0,40,35,3,23,0,1,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,2,0,0,2,0,0,0,3,3,1,4,0,0,1,0,0,0,0,1,2,1,42,7,1,5,4,14,43,0,3,1,0,0,0,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,0,0,0,0,0,0,0,0,0,0,1,1,0,1,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,1,0,0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,7,6,77,22,0,1,0,0,6,4,1,0,0,3,2,47,29,0,1,0,0,1,0,0,0,0,0,1,39,7,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,1,11,52,112,41,1,1,1,11,25,80,1,1,0,6,27,100,66,2,1,0,0,5,43,4,1,0,14,23,112,29,0,2,9,175,255,255,255,255,183,9,2,2,1,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,11,198,80,2,4,1,0,24,86,95,13,1,2,0,136,118,14,5,1,0,16,30,116,18,1,1,14,130,82,23,3,0,147,255,250,251,253,251,255,137,1,151,209,61,0,2,0,0,1,2,0,0,0,0,0,0,0,3,2,170,198,5,4,4,0,77,206,1,4,1,3,1,147,209,1,4,2,0,26,145,62,17,2,1,13,227,108,0,5,32,248,252,254,255,255,254,252,246,24,54,245,223,26,5,24,53,0,0,0,0,0,0,2,4,4,6,0,174,255,134,0,5,1,24,244,114,0,6,6,0,97,255,143,0,4,1,28,239,78,0,5,4,0,157,248,47,0,71,255,254,255,255,255,255,251,255,81,70,254,255,113,0,177,143,15,46,0,1,2,3,0,0,0,0,67,255,255,255,140,4,3,43,246,255,55,0,0,6,225,255,255,134,5,5,0,193,243,29,0,0,28,240,255,224,91,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,52,125,136,100,220,255,127,71,76,0,0,175,254,252,236,100,48,146,255,211,145,156,4,0,60,252,255,195,37,7,166,255,223,222,233,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,11,7,140,188,251,255,255,255,255,147,19,91,132,131,145,255,255,253,255,255,255,255,213,46,24,59,71,60,208,255,251,255,249,221,255,211,20,31,82,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,30,35,84,189,254,255,255,255,222,193,221,255,255,255,255,241,193,253,255,251,255,239,123,77,210,253,247,234,255,255,254,250,252,255,242,38,0,4,6,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,2,0,85,255,217,229,220,33,97,226,255,255,242,251,85,22,255,245,254,246,178,158,255,255,253,253,255,198,145,255,255,255,255,88,0,4,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,6,3,3,108,166,47,29,181,0,0,114,206,210,218,188,0,131,173,75,148,58,120,78,106,253,255,237,253,66,203,169,88,106,209,63,2,3,0,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,89,49,0,4,1,69,72,2,129,21,3,145,112,12,110,76,128,90,24,120,98,0,0,124,193,101,85,164,104,156,141,12,0,0,56,137,0,4,0,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,33,1,1,0,4,6,0,4,2,15,107,29,49,76,0,32,9,0,31,5,2,2,86,108,77,0,45,2,92,78,0,7,4,9,54,0,1,0,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,2,0,0,0,0,0,0,0,2,2,0,4,2,2,0,0,0,0,0,0,1,4,17,42,4,0,0,10,51,1,1,0,0,0,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,1,0,1,0,0,0,0,0,0,0,2,1,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,0,0,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,2,57,15,0,1,0,0,6,4,1,0,0,3,2,47,29,0,1,0,0,2,0,0,0,0,0,1,39,7,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,13,34,114,41,1,1,1,11,25,80,1,1,0,6,27,100,66,2,1,0,5,6,64,5,1,0,14,23,112,29,0,2,9,175,255,255,255,255,183,9,1,3,1,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,10,164,80,13,3,1,0,24,86,95,13,1,2,0,136,118,14,5,0,0,17,47,116,23,1,1,14,130,82,23,3,0,147,255,250,251,253,251,255,136,5,162,209,62,0,2,0,0,1,2,0,0,0,0,0,0,0,2,5,197,162,0,5,3,0,77,206,1,4,1,3,1,147,209,1,4,2,0,32,183,43,10,2,1,13,227,108,0,5,32,248,252,254,255,255,254,252,245,26,54,245,223,26,5,24,53,0,0,0,0,0,0,1,3,3,5,0,150,255,92,0,5,1,24,244,114,0,6,6,0,97,255,143,0,3,1,16,228,119,0,6,4,0,157,248,47,0,71,255,254,255,255,255,255,251,255,80,71,254,255,113,0,177,143,15,46,0,1,3,4,0,0,0,0,38,249,255,255,96,5,3,43,246,255,55,0,0,6,225,255,255,136,7,6,1,202,255,59,0,0,28,240,255,224,91,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,12,67,77,46,188,255,179,134,121,0,0,175,254,252,236,100,48,146,255,212,138,148,0,0,90,255,251,229,63,7,167,255,223,222,233,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,10,7,101,127,218,255,255,254,255,182,29,88,135,131,145,255,255,252,255,255,255,255,208,43,56,110,120,102,230,255,252,255,254,221,255,211,20,31,82,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,31,34,127,224,255,251,252,252,244,206,216,255,255,255,255,240,197,255,255,251,252,248,177,137,249,255,255,255,255,252,255,250,252,255,236,39,0,4,6,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,1,0,141,229,253,254,255,74,93,225,255,255,243,255,90,3,231,245,254,255,123,124,237,255,254,245,255,157,107,255,255,255,255,115,0,5,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,8,1,100,125,55,139,94,189,93,0,166,229,213,219,135,0,17,224,51,113,143,132,0,116,244,247,225,232,73,170,153,87,173,145,143,12,1,1,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,89,48,2,83,0,4,115,119,24,120,54,121,117,1,111,94,1,74,140,16,101,34,22,42,135,119,60,136,22,162,141,104,0,41,15,76,105,0,3,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,33,0,0,1,0,27,33,0,18,18,0,105,5,40,100,0,25,4,0,30,7,0,117,21,71,103,60,0,28,92,47,4,0,0,5,61,0,1,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,2,2,0,0,0,0,1,0,0,1,5,2,0,4,0,0,0,1,0,0,2,27,0,15,20,0,2,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,0,0,0,1,1,0,1,1,0,0,0,0,0,0,1,1,0,1,0,0,0,1,0,0,0,0,1,2,2,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,6,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,2,57,15,0,1,0,0,6,4,1,0,0,5,7,62,42,0,1,0,0,2,0,0,0,0,0,1,39,7,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,13,34,114,41,1,1,1,11,25,80,1,1,0,5,41,106,62,4,1,0,5,6,64,5,1,0,14,23,112,29,0,2,9,175,255,255,255,255,183,9,0,5,1,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,10,164,80,13,3,1,0,24,86,95,13,1,2,0,166,131,0,5,0,0,17,47,116,23,1,1,14,130,82,23,3,0,147,255,250,251,253,251,255,134,14,172,208,62,0,2,0,0,1,2,0,0,0,0,0,0,0,2,5,197,162,0,5,3,0,77,206,1,4,1,4,1,116,232,25,1,4,0,32,183,43,10,2,1,13,227,108,0,5,32,248,252,254,255,255,254,252,244,30,53,245,223,26,5,24,53,0,0,0,0,0,0,1,3,3,5,0,150,255,92,0,5,1,24,244,114,0,6,7,0,125,255,182,0,2,2,16,228,119,0,6,4,0,157,248,47,0,71,255,254,255,255,255,255,251,255,79,71,254,255,113,0,177,143,15,46,0,1,3,4,0,0,0,0,38,249,255,255,96,5,3,43,246,255,55,0,0,25,242,255,255,186,10,6,2,202,255,59,0,0,28,240,255,224,91,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,12,67,77,46,188,255,179,134,121,0,0,175,253,253,236,143,103,188,255,167,77,92,0,0,90,255,251,229,63,7,167,255,223,222,233,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,10,7,101,127,218,255,255,254,255,182,30,88,135,131,145,255,255,254,255,255,255,255,181,22,59,108,120,102,230,255,252,255,254,221,255,211,20,31,82,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,31,34,125,225,255,252,251,252,242,208,214,255,255,255,255,237,153,254,255,255,253,233,144,143,248,255,255,255,255,251,254,251,253,255,236,39,0,4,6,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,1,0,159,234,251,255,255,87,82,239,255,255,240,247,85,23,255,225,226,239,60,127,243,255,253,244,255,167,107,255,255,255,255,113,0,5,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,10,0,109,101,107,112,50,198,121,41,150,204,218,226,181,0,81,165,86,9,188,23,0,81,232,249,232,229,23,146,193,99,192,87,162,24,1,1,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,90,44,17,138,0,23,25,32,91,83,185,9,88,60,101,115,60,3,39,102,0,113,52,3,91,166,34,131,95,175,67,79,95,102,0,56,117,0,2,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,29,12,20,1,0,0,18,17,12,20,0,35,118,70,7,107,0,4,7,1,2,6,1,116,73,15,103,0,82,0,24,61,14,4,0,12,0,0,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,0,0,0,1,1,0,0,0,0,1,0,6,1,0,4,0,0,0,0,0,0,0,24,0,9,22,1,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,1,0,0,0,1,1,1,1,0,0,0,0,1,0,0,0,0,0,0,0,0,0,3,0,0,0,3,0,1,2,1,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,3,6,0,36,88,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,1,0,0,0,0,0,6,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,9,166,57,1,2,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3,2,57,15,0,1,0,0,2,0,0,0,0,5,7,62,42,0,1,0,0,2,0,0,0,0,3,3,59,11,0,1,0,0,68,127,197,168,0,1,1,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,13,34,114,41,1,1,1,5,19,59,0,1,1,5,41,106,62,4,1,0,5,6,64,5,1,0,14,36,117,33,1,2,9,175,255,255,255,255,183,9,0,7,0,0,1,0,1,2,0,0,0,0,0,0,0,0,1,1,10,164,80,13,3,1,0,21,64,108,11,1,2,0,166,131,0,5,0,0,17,47,116,23,1,1,16,170,68,13,4,0,147,255,250,251,253,251,255,132,21,178,207,62,0,2,0,0,1,2,0,0,0,0,0,0,0,2,5,197,162,0,5,3,0,65,177,16,7,1,4,1,116,232,25,1,4,0,32,183,43,10,2,2,8,211,146,0,4,32,248,252,254,255,255,254,252,244,33,51,245,223,26,5,24,53,0,0,0,0,0,0,1,3,3,5,0,150,255,92,0,6,0,45,247,66,0,7,7,0,125,255,182,0,2,2,16,228,119,0,7,5,0,167,255,82,0,71,255,254,255,255,255,255,251,255,79,71,254,255,113,0,177,143,15,46,0,1,3,4,0,0,0,0,38,249,255,255,96,4,3,20,241,241,22,0,0,25,242,255,255,186,10,6,2,202,255,59,0,0,51,253,255,255,142,70,255,254,255,255,255,255,251,254,133,134,255,253,199,152,165,0,125,252,10,0,0,0,12,67,77,46,188,255,182,138,121,0,0,144,255,255,205,137,103,188,255,167,77,92,0,0,90,255,252,229,88,47,201,255,179,173,214,39,249,255,255,255,255,255,254,255,221,253,255,251,255,154,0,27,233,229,10,7,100,127,219,255,255,254,255,177,15,58,89,95,106,249,255,251,255,255,255,255,181,22,59,108,120,102,230,255,252,255,255,254,255,172,0,13,49,4,216,254,249,253,252,251,254,237,195,255,253,251,253,112,30,209,255,157,31,34,126,227,255,253,251,252,245,158,162,255,255,255,255,253,168,255,255,255,249,225,144,143,248,255,255,255,255,243,255,254,250,254,216,12,2,3,2,0,97,255,255,255,255,255,255,238,221,254,254,254,255,218,229,255,244,24,0,2,0,111,255,246,255,255,89,147,254,255,252,243,255,119,112,192,237,221,255,99,125,241,255,253,244,255,170,73,242,249,255,255,57,0,3,0,0,1,0,74,164,200,202,143,217,255,255,253,252,251,253,255,255,245,78,29,6,2,2,218,137,36,50,167,89,12,187,234,253,241,190,84,127,6,137,63,144,136,0,111,252,250,237,201,19,62,217,40,147,139,103,1,2,0,0,0,1,0,0,0,0,0,34,175,245,255,255,255,255,252,194,53,0,89,51,0,57,125,0,0,0,20,135,129,41,140,42,97,161,111,0,0,88,129,21,74,68,119,152,37,97,127,0,119,106,4,119,0,28,0,0,0,0,0,0,3,3,1,1,1,0,36,63,47,80,85,56,65,50,0,11,117,34,1,21,11,0,3,5,0,109,70,0,43,0,88,39,92,18,1,4,8,0,0,13,15,99,26,17,134,2,29,0,4,29,0,0,0,0,0,0,0,0,0,0,2,0,45,99,130,111,64,57,57,58,102,128,89,123,57,0,2,0,0,0,0,1,0,18,2,2,0,1,24,4,0,3,0,0,0,1,0,0,0,21,13,0,23,0,0,2,0,0,0,1,0,0,0,0,0,0,0,0,1,0,13,35,38,48,60,63,67,62,56,45,36,6,0,1,0,1,1,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,1,0,0,1,0,0,1,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,1,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,1,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
};
const int EV_TOTAL = 140;
const int EV_GN = 140;
struct EvGl { float x, y, vx, vy; int8_t life; bool plus; };
EvGl evGl[EV_GN];
struct EvPose { float cx, cy, sc, sx, ang; };
float evSm(float x) { x = min(1.0f, max(0.0f, x)); return x * x * (3 - 2 * x); }
EvPose evPose(int f) {
  float t = f / (float)(EV_TOTAL - 1);
  float u = evSm((t - 0.38f) / 0.34f);                       // the turn happens as it crosses the moon
  EvPose p;
  p.sc = 1.0f - 0.55f * powf(t, 1.1f) - 0.1f * u;            // it gets smaller as it flies away
  p.ang = 3 + 4 * t + 16 * u;                                // nose swings up towards the moon
  p.sx = 1.0f - 0.38f * u;                                   // foreshortened as it turns away from us
  p.cx = -20 + t * 340 - 30 * u * (1 - t) * 0.6f;
  p.cy = 88 - 14 * t - 52 * u * (0.4f + 0.6f * t);
  return p;
}
void evStep(int f) {                                         // one animation frame of glitter: spawn behind the sleigh, drift, fade
  EvPose p = evPose(f);
  float th = p.ang * 0.0174533f;
  float rx = p.cx - (EV_W * p.sc * p.sx / 2) * cosf(th), ry = p.cy + (EV_W * p.sc * p.sx / 2) * sinf(th) + EV_H * p.sc * 0.1f;
  int n = max(2, (int)(4 * p.sc + 1));
  for (int k = 0; k < n; k++) for (int i = 0; i < EV_GN; i++) if (evGl[i].life <= 0) {
    evGl[i].x = rx + xmRs(0, 3) * p.sc; evGl[i].y = ry + xmRs(-2, 3) * p.sc;
    evGl[i].life = 16 + (int)(xmR() * 15); evGl[i].vx = xmRs(-0.5f, -0.1f); evGl[i].vy = xmRs(-0.1f, 0.3f) - 0.05f; evGl[i].plus = xmR() < 0.25f;
    break;
  }
  for (int i = 0; i < EV_GN; i++) if (evGl[i].life > 0) { evGl[i].x += evGl[i].vx; evGl[i].y += evGl[i].vy; evGl[i].life--; }
}
void evSleigh(int y0, int y1, const EvPose& p, int ph) {
  float w = EV_W * p.sc * p.sx, h = EV_H * p.sc;
  float th = p.ang * 0.0174533f, c = cosf(th), sn = sinf(th);
  int ex = (int)(0.5f * (fabsf(w * c) + fabsf(h * sn))) + 2, ey = (int)(0.5f * (fabsf(w * sn) + fabsf(h * c))) + 2;
  int ya = max((int)p.cy - ey, y0), yb = min((int)p.cy + ey, y1 - 1);
  int xa = max((int)p.cx - ex, 0), xb = min((int)p.cx + ex, 319);
  const uint8_t* m = EV_MASK[ph % 7];
  float isx = 1.0f / (p.sc * p.sx), isy = 1.0f / p.sc;
  for (int py = ya; py <= yb; py++) for (int px = xa; px <= xb; px++) {
    int acc = 0;
    for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) {
      float dx = px + 0.25f + 0.5f * a - p.cx, dy = py + 0.25f + 0.5f * b - p.cy;
      float sxp = (dx * c - dy * sn) * isx + EV_W * 0.5f, syp = (dx * sn + dy * c) * isy + EV_H * 0.5f;
      if (sxp >= 0 && syp >= 0 && sxp < EV_W && syp < EV_H) acc += pgm_read_byte(&m[(int)syp * EV_W + (int)sxp]);
    }
    if (acc > 20) compSpr.drawPixel(px, py - y0, xmBlend(compSpr.readPixel(px, py - y0), 4, 5, 11, acc / 1020.0f));
  }
}
void evStrip(int s, int f, float mA, const EvPose& p) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  drawSceneRect(0, y0, 320, y1, 0);                          // background, clock, calendar strip
  if (mA > 0.01f && y0 < 112) {                              // the moon, fading in and out (the tiles go in front of it)
    uint16_t h1 = xmBlend(P.bg, 255, 236, 170, 0.063f * mA);
    uint16_t h2 = xmBlend(h1, 255, 236, 170, 0.102f * mA);
    uint16_t h3 = xmBlend(h2, 255, 236, 170, 0.172f * mA);
    gfx.fillCircle(160, 52, 58, h1); gfx.fillCircle(160, 52, 48, h2); gfx.fillCircle(160, 52, 40, h3);
    gfx.fillCircle(160, 52, 32, xmBlend(h3, 254, 244, 208, mA));
    uint16_t cr = xmBlend(h3, 238, 226, 178, mA);
    gfx.fillCircle(148, 44, 6, cr); gfx.fillCircle(170, 60, 5, cr); gfx.fillCircle(160, 34, 3, cr); gfx.fillCircle(146, 62, 3, cr); gfx.fillCircle(174, 42, 3, cr);
  }
  if (!(WX >= 320 || ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty - 12 >= y1 || ty + th + 2 <= y0)) drawTile(i); }
  if (y0 < 24 && xmLightsOn()) xmDrawLights();               // the hanging lights stay on
  for (int i = 0; i < EV_GN; i++) if (evGl[i].life > 0) {    // glitter
    EvGl& q = evGl[i];
    float k = min(1.0f, q.life / 14.0f);
    int r = 255, g = (q.life % 3) ? 232 : ((q.life % 2) ? 255 : 200), b = (q.life % 3) ? 150 : ((q.life % 2) ? 255 : 110);
    uint16_t col = gfx.color565((uint8_t)(r * k), (uint8_t)(g * k), (uint8_t)(b * k));
    int x = (int)q.x, y = (int)q.y;
    gfx.drawPixel(x, y, col);
    if (q.plus) { gfx.drawPixel(x - 1, y, col); gfx.drawPixel(x + 1, y, col); gfx.drawPixel(x, y - 1, col); gfx.drawPixel(x, y + 1, col); }
  }
  evSleigh(y0, y1, p, f);
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
void runChristmasEve() {
  if (sleepMode) return;
  compSpr.setColorDepth(16);
  bool ok = compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("christmas eve: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); return; }
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  for (int i = 0; i < EV_GN; i++) evGl[i].life = 0;
  bool aborted = false;
  uint32_t t0 = millis();
  int stepped = -1;
  while (true) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int f = (int)((now - t0) / FW_STEP_MS);                  // time-based, so a slow redraw only costs smoothness, not length
    if (f >= EV_TOTAL) break;
    while (stepped < f) { stepped++; evStep(stepped); if (stepped % 5 == 0) xmPhase++; }   // glitter and the light blink advance frame by frame
    float mA = min(1.0f, f / 12.0f) * min(1.0f, (EV_TOTAL - 1 - f) / 12.0f);
    EvPose p = evPose(f);
    for (int s = 0; s < 10; s++) evStrip(s, f, mA, p);
  }
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back (lights included)
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite();
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}


// ---------------- Valentine's Day: soft hearts rise and sway (8 AM, noon, 4 PM, 8 PM; not in sleep mode) ----------------
// Some hearts float behind the tiles and some in front; they fade in near the bottom and out near the top.
const int VL_TOTAL = 130;
const int VL_N = 34;
struct VlHeart { float x, r, sp, ph, amp, y0, rot; uint8_t c; bool front; };
VlHeart vlH[VL_N];
void vlInit() {
  static const uint8_t PK[5][3] = {{255, 95, 140}, {255, 60, 95}, {255, 140, 175}, {235, 45, 85}, {255, 180, 205}};
  for (int i = 0; i < VL_N; i++) {
    VlHeart& h = vlH[i];
    h.x = xmRs(10, 310); h.r = xmRs(4.5f, 11); h.sp = xmRs(0.9f, 2.0f); h.ph = xmRs(0, 6.28f); h.amp = xmRs(4, 12);
    h.y0 = xmRs(240, 520); h.rot = xmRs(-0.3f, 0.3f); h.c = (uint8_t)(xmR() * 5) % 5; h.front = xmR() < 0.45f;
  }
  (void)PK;
}
void vlHeartDraw(float cx, float cy, float r, float rot, int ci, float a, int y0) {   // a heart = two round lobes and a point, mixed into whatever is behind it
  static const uint8_t PK[5][3] = {{255, 95, 140}, {255, 60, 95}, {255, 140, 175}, {235, 45, 85}, {255, 180, 205}};
  float cs = cosf(rot), sn = sinf(rot);
  auto X = [&](float dx, float dy) { return (int)(cx + dx * cs - dy * sn + 0.5f); };
  auto Y = [&](float dx, float dy) { return (int)(cy + dx * sn + dy * cs + 0.5f); };
  int px = (int)cx, py = (int)cy;
  if (py - y0 < 0 || py - y0 >= FW_STRIP) {}                 // (centre outside this strip: still draw the part that falls inside)
  int rr = max(2, (int)(0.52f * r + 0.5f));
  uint16_t under = (py - y0 >= 0 && py - y0 < FW_STRIP && px >= 0 && px < 320) ? compSpr.readPixel(px, py - y0) : P.bg;
  uint16_t col = xmBlend(under, PK[ci][0], PK[ci][1], PK[ci][2], a);
  gfx.fillCircle(X(-0.47f * r, -0.28f * r), Y(-0.47f * r, -0.28f * r), rr, col);
  gfx.fillCircle(X(0.47f * r, -0.28f * r), Y(0.47f * r, -0.28f * r), rr, col);
  gfx.fillTriangle(X(-0.97f * r, -0.12f * r), Y(-0.97f * r, -0.12f * r), X(0.97f * r, -0.12f * r), Y(0.97f * r, -0.12f * r), X(0, 0.98f * r), Y(0, 0.98f * r), col);
  if (r > 6.5f) gfx.drawPixel(X(-0.4f * r, -0.4f * r), Y(-0.4f * r, -0.4f * r), xmBlend(col, 255, 255, 255, 0.5f));
}
void vlLayer(bool front, int f, float fade, int y0, int y1) {
  for (int i = 0; i < VL_N; i++) {
    VlHeart& h = vlH[i];
    if (h.front != front) continue;
    float y = h.y0 - f * h.sp * 1.6f;
    if (y < -20 || y > 260 || y + h.r < y0 - 2 || y - h.r > y1 + 2) continue;
    float x = h.x + h.amp * sinf(f * 0.07f + h.ph);
    float a = (y > 220 ? min(1.0f, (250 - y) / 30.0f) : 1.0f) * min(1.0f, max(0.0f, (y + 10) / 50.0f)) * fade;
    vlHeartDraw(x, y, h.r, h.rot + 0.15f * sinf(f * 0.07f + h.ph), h.c, a * (front ? 0.9f : 0.7f), y0);
  }
}
void vlStrip(int s, int f, float fade) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  drawSceneRect(0, y0, 320, y1, 0);                          // background, clock, calendar strip
  vlLayer(false, f, fade, y0, y1);                           // hearts behind the tiles
  if (!(WX >= 320 || ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty - 12 >= y1 || ty + th + 2 <= y0)) drawTile(i); }
  vlLayer(true, f, fade, y0, y1);                            // hearts in front
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
void runValentine() {
  if (sleepMode) return;
  compSpr.setColorDepth(16);
  bool ok = compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("valentine: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); return; }
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  xmSeed = millis() | 1u; vlInit();
  bool aborted = false;
  uint32_t t0 = millis();
  while (true) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int f = (int)((now - t0) / FW_STEP_MS);                  // time-based, so a slow redraw only costs smoothness, not length
    if (f >= VL_TOTAL) break;
    float fade = min(1.0f, (VL_TOTAL - 1 - f) / 12.0f);
    for (int s = 0; s < 10; s++) vlStrip(s, f, fade);
  }
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite();
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}


// ---------------- Martin Luther King Jr. Day (third Monday of January): white doves fly across (8 AM, noon, 4 PM, 8 PM; not in sleep mode) ----------------
// Seven doves on gentle rising arcs; every other one flies in front of the tiles, the rest behind them (a little dimmer).
const int ML_TOTAL = 180;
const int ML_N = 7;
struct MlDove { float x0, y, s, sp, amp, ph; bool front; };
MlDove mlD[ML_N];
void mlInit() {
  for (int i = 0; i < ML_N; i++) {
    MlDove& d = mlD[i];
    d.x0 = -60 - i * 32 - xmRs(0, 20); d.y = xmRs(30, 190); d.s = xmRs(0.7f, 1.25f); d.sp = xmRs(3.4f, 4.0f); d.amp = xmRs(5, 12); d.ph = xmRs(0, 6.28f); d.front = (i % 2) == 0;
  }
}
void mlDoveDraw(float cx, float cy, float s, float fl, float a, int y0) {
  int ry = (int)cy - y0;
  uint16_t under = (ry >= 0 && ry < FW_STRIP && cx >= 0 && cx < 320) ? compSpr.readPixel((int)cx, ry) : P.bg;
  uint16_t W = xmBlend(under, 255, 255, 255, a), SH = xmBlend(under, 205, 215, 235, a);
  auto I = [](float v) { return (int)(v + 0.5f); };
  gfx.fillTriangle(I(cx - 2 * s), I(cy - s), I(cx - 10 * s), I(cy - (8 + fl * 9) * s), I(cx - 18 * s), I(cy - (5 + fl * 10) * s), SH);   // far wing
  gfx.fillTriangle(I(cx - 2 * s), I(cy - s), I(cx - 18 * s), I(cy - (5 + fl * 10) * s), I(cx - 8 * s), I(cy + s), SH);
  gfx.fillTriangle(I(cx - 14 * s), I(cy + s), I(cx - 24 * s), I(cy + 3 * s), I(cx - 14 * s), I(cy + 4 * s), W);                           // tail
  gfx.fillEllipse(I(cx), I(cy + s), max(2, I(10 * s)), max(2, I(4.6f * s)), W);                                                          // body
  gfx.fillEllipse(I(cx + 9 * s), I(cy - 2 * s), max(2, I(3.6f * s)), max(2, I(3.2f * s)), W);                                           // head
  gfx.fillTriangle(I(cx + 12 * s), I(cy - 2.5f * s), I(cx + 16 * s), I(cy - 1.8f * s), I(cx + 12 * s), I(cy - s), xmBlend(under, 255, 190, 110, a));   // beak
  gfx.drawPixel(I(cx + 10 * s), I(cy - 3 * s), xmBlend(under, 30, 30, 40, a));                                                           // eye
  gfx.fillTriangle(I(cx + 2 * s), I(cy - s), I(cx - 6 * s), I(cy - (8 + fl * 10) * s), I(cx - 16 * s), I(cy - (4 + fl * 11) * s), W);   // near wing
  gfx.fillTriangle(I(cx + 2 * s), I(cy - s), I(cx - 16 * s), I(cy - (4 + fl * 11) * s), I(cx - 6 * s), I(cy + 2 * s), W);
}
void mlLayer(bool front, int f, float fade, int y0, int y1) {
  for (int i = 0; i < ML_N; i++) {
    MlDove& d = mlD[i];
    if (d.front != front) continue;
    float x = d.x0 + f * d.sp, y = d.y + d.amp * sinf(f * 0.05f + d.ph) - f * 0.12f;
    float s = d.s * (front ? 1.0f : 0.85f);
    if (x < -40 || x > 360 || y + 14 * s < y0 || y - 14 * s > y1) continue;
    mlDoveDraw(x, y, s, sinf(f * 0.45f + d.ph * 3), (front ? 1.0f : 0.75f) * fade, y0);
  }
}
void mlStrip(int s, int f, float fade) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  drawSceneRect(0, y0, 320, y1, 0);
  mlLayer(false, f, fade, y0, y1);                           // doves behind the tiles
  if (!(WX >= 320 || ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty - 12 >= y1 || ty + th + 2 <= y0)) drawTile(i); }
  mlLayer(true, f, fade, y0, y1);                            // doves in front
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
void runMLK() {
  if (sleepMode) return;
  compSpr.setColorDepth(16);
  bool ok = compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("mlk day: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); return; }
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  xmSeed = millis() | 1u; mlInit();
  bool aborted = false;
  uint32_t t0 = millis();
  while (true) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int f = (int)((now - t0) / FW_STEP_MS);                  // time-based, so a slow redraw only costs smoothness, not length
    if (f >= ML_TOTAL) break;
    float fade = min(1.0f, (ML_TOTAL - 1 - f) / 10.0f);
    for (int s = 0; s < 10; s++) mlStrip(s, f, fade);
  }
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite();
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}


// ---------------- Easter: sunrise and a glowing gold cross (8 AM, noon, 4 PM, 8 PM; not in sleep mode) ----------------
// A pastel dawn rises from the bottom, a golden glow builds, rays slowly turn, a cross of light rises with the sun, then "HE IS RISEN".
const int ES_TOTAL = 170;
uint16_t esRow[240];
void esDawnRows(int f) {                                     // the dawn colour for every screen row, already mixed into the background
  float fa = min(1.0f, f / 30.0f) * min(1.0f, (ES_TOTAL - f) / 25.0f);
  float h = min(1.0f, f / 90.0f) * 0.95f;
  for (int y = 0; y < 240; y++) {
    float yy = y / 239.0f;
    float k = min(1.0f, max(0.0f, (yy - (1 - h)) / max(h, 0.001f)));
    float r = 14 + (255 - 14) * powf(k, 1.3f) * 0.9f, g = 18 + (185 - 18) * powf(k, 1.5f) * 0.75f, b = 30 + (205 - 30) * powf(k, 1.2f) * 0.55f;
    esRow[y] = xmBlend(P.bg, (int)r, (int)g, (int)b, fa * min(1.0f, k * 1.5f));
  }
}
void esBlendRect(int x0, int y0, int x1, int y1, int r, int g, int b, float a, int sy0, int sy1) {   // mix a colour into whatever is already there
  x0 = max(x0, 0); x1 = min(x1, 319); y0 = max(y0, sy0); y1 = min(y1, sy1 - 1);
  if (a <= 0.01f) return;
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) compSpr.drawPixel(x, y - sy0, xmBlend(compSpr.readPixel(x, y - sy0), r, g, b, a));
}
void esRays(int f, float A, int y0, int y1) {                // 14 soft wedges of light turning slowly round the cross
  if (A <= 0.01f) return;
  const float cx = 160, cy = 118, hw = 0.075f;
  for (int i = 0; i < 14; i++) {
    float a0 = 6.2832f * i / 14 + f * 0.004f;
    float c1 = cosf(a0 - hw), s1 = sinf(a0 - hw), c2 = cosf(a0 + hw), s2 = sinf(a0 + hw), sm = sinf(a0);
    for (int y = y0; y < y1; y++) {
      float dy = y - cy, xa, xb;
      bool v1 = (s1 * dy > 0) || (dy == 0 && fabsf(s1) < 1e-4f), v2 = (s2 * dy > 0) || (dy == 0 && fabsf(s2) < 1e-4f);
      if (!v1 && !v2 && sm * dy <= 0) continue;
      xa = v1 ? cx + dy * c1 / s1 : cx + (c1 >= 0 ? 4000.0f : -4000.0f);
      xb = v2 ? cx + dy * c2 / s2 : cx + (c2 >= 0 ? 4000.0f : -4000.0f);
      if (!v1 && !v2) continue;
      int xl = (int)max(0.0f, min(xa, xb)), xr = (int)min(319.0f, max(xa, xb));
      for (int x = xl; x <= xr; x++) compSpr.drawPixel(x, y - y0, xmBlend(compSpr.readPixel(x, y - y0), 255, 236, 170, 0.133f * A));
    }
  }
}
void esStrip(int s, int f) {
  int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
  float fa = min(1.0f, f / 30.0f) * min(1.0f, (ES_TOTAL - f) / 25.0f);
  gfx.target(&compSpr, 0, y0);
  gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
  for (int y = y0; y < y1; y++) gfx.fillRect(0, y, 320, 1, esRow[y]);                       // the dawn
  float gA = min(1.0f, f / 80.0f) * fa;                                                      // the golden glow behind the cross
  if (gA > 0.01f && y0 < 270) for (int j = 0; j < 12; j++) {
    float rr = 150.0f * (1 - j / 12.0f), k = 1 - rr / 150.0f;
    gfx.fillCircle(160, 118, (int)rr, xmBlend(esRow[118], 255, 225, 160, gA * k * k));
  }
  esRays(f, min(1.0f, max(0.0f, (f - 40) / 40.0f)) * fa, y0, y1);
  drawSceneRect(0, y0, 320, y1, 16);                                                         // clock and calendar strip
  if (y0 < 78 && fa > 0.02f) for (int y = max(y0, ROW1_Y - 6); y < min(y1, ROW1_Y + 66); y++)   // the clock draws a plain box: tint it like the dawn around it
    for (int x = PAD; x < PAD + LEFT_W; x++) if (compSpr.readPixel(x, y - y0) == P.bg) compSpr.drawPixel(x, y - y0, esRow[y]);
  if (!(ROW1_Y >= y1 || ROW1_Y + ROW1_H <= y0)) drawWeather();
  for (int i = 0; i < 6; i++) { int tx, ty, th; tileGeom(i, &tx, &ty, &th); if (!(ty >= y1 || ty + th + 2 <= y0)) drawTile(i); }
  float rise = min(1.0f, f / 60.0f); rise = rise * rise * (3 - 2 * rise);
  float A = min(1.0f, f / 40.0f) * min(1.0f, (ES_TOTAL - f) / 22.0f);
  float h = rise * 92;
  if (h >= 8 && A > 0.01f) {                                                                 // the cross of light: pulsing halo, cream core
    float cx = 160, cy = 132 - 12 * rise, w = h * 0.12f, pulse = 0.75f + 0.25f * sinf(f * 0.12f);
    static const float G[3] = {3.2f, 2.2f, 1.4f}, AL[3] = {40 / 255.0f, 70 / 255.0f, 120 / 255.0f};
    for (int i = 0; i < 3; i++) {
      float e = w * (G[i] - 1) / 2, al = AL[i] * pulse * A;
      esBlendRect((int)(cx - w * G[i] / 2), (int)(cy - h / 2 - e), (int)(cx + w * G[i] / 2), (int)(cy + h / 2 + e), 255, 220, 130, al, y0, y1);
      esBlendRect((int)(cx - h * 0.3f - e), (int)(cy - h * 0.28f - e), (int)(cx + h * 0.3f + e), (int)(cy - h * 0.28f + w + e), 255, 220, 130, al, y0, y1);
    }
    esBlendRect((int)(cx - w / 2), (int)(cy - h / 2), (int)(cx + w / 2), (int)(cy + h / 2), 255, 246, 214, A, y0, y1);
    esBlendRect((int)(cx - h * 0.3f), (int)(cy - h * 0.28f), (int)(cx + h * 0.3f), (int)(cy - h * 0.28f + w), 255, 246, 214, A, y0, y1);
  }
  float ta = min(1.0f, max(0.0f, (f - 95) / 22.0f)) * min(1.0f, (ES_TOTAL - f) / 22.0f);
  if (ta > 0.01f) {                                                                          // the message, no panel behind it
    useFree(&FreeSansBold12pt7b); gfx.setTextDatum(MC_DATUM);
    gfx.setTextColor(xmBlend(P.panel, 60, 30, 60, ta * 0.6f)); gfx.drawString("HE IS RISEN", 161, 200);
    gfx.setTextColor(xmBlend(P.panel, 255, 248, 225, ta));     gfx.drawString("HE IS RISEN", 160, 199);
  }
  gfx.target(&tft, 0, 0);
  compSpr.pushSprite(0, y0);
}
void runEaster() {
  if (sleepMode) return;
  compSpr.setColorDepth(16);
  bool ok = compSpr.createSprite(320, FW_STRIP) != nullptr;
  Serial.printf("easter: start, %s, free heap %u\n", ok ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  if (!ok) { compSpr.deleteSprite(); return; }
  { uint32_t w = millis(); while (ts.touched() && millis() - w < 1500) delay(10); }
  delay(100);
  bool aborted = false;
  uint32_t t0 = millis();
  while (true) {
    uint32_t now = millis();
    if (ts.touched()) { aborted = true; break; }
    lightTick();
    if (sleepMode) { aborted = true; break; }
    int f = (int)((now - t0) / FW_STEP_MS);                  // time-based, so a slow redraw only costs smoothness, not length
    if (f >= ES_TOTAL) break;
    esDawnRows(f);
    for (int s = 0; s < 10; s++) esStrip(s, f);
  }
  if (!sleepMode) {
    for (int s = 0; s < 10; s++) {                           // put the plain dashboard back
      int y0 = s * FW_STRIP, y1 = min(y0 + FW_STRIP, 240);
      gfx.target(&compSpr, 0, y0);
      gfx.setTextDatum(TL_DATUM); gfx.setTextSize(1); gfx.setTextFont(1);
      drawSceneRect(0, y0, 320, y1);
      gfx.target(&tft, 0, 0);
      compSpr.pushSprite(0, y0);
    }
  }
  compSpr.deleteSprite();
  if (aborted) { uint32_t w = millis(); while (ts.touched() && millis() - w < 400) delay(5); }
}

// ---------------- ticker keyboard (6 x 5 grid) ----------------
const char* KB_LABELS[30] = {
  "A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V","W","X","Y","Z",
  "DEL","CLR","ESC","OK"
};
const int KB_X0 = 4, KB_Y0 = 44, KB_W = 52, KB_H = 38;

void drawKbText() {
  gfx.fillRoundRect(6, 6, 308, 32, 8, P.panel);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(ML_DATUM);
  gfx.drawString(kbText + "_", 16, 22);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MR_DATUM);
  gfx.drawString("TILE " + String(kbTile + 1), 306, 22);
}

void drawKey(int i) {
  int kx = KB_X0 + (i % 6) * KB_W, ky = KB_Y0 + (i / 6) * KB_H;
  uint16_t fill = P.panel, txt = P.text;
  if (i == 29) { fill = P.up; txt = P.bg; }
  if (i == 28) { txt = P.down; }
  gfx.fillRoundRect(kx + 2, ky + 2, KB_W - 4, KB_H - 4, 6, fill);
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(txt);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString(KB_LABELS[i], kx + KB_W / 2, ky + KB_H / 2);
}

void drawKeyboard() {
  gfx.fillScreen(P.bg);
  drawKbText();
  for (int i = 0; i < 30; i++) drawKey(i);
}

void drawLayout();                              // the Customize screen (defined below)
bool kbFromLayout = false;                      // keyboard was opened from the Customize screen

void closeKeyboard() {
  if (kbFromLayout) { kbFromLayout = false; mode = MODE_LAYOUT; drawLayout(); }
  else { mode = MODE_MAIN; redrawAll(); }
}

void openKeyboard(int tile) {
  kbTile = tile;
  kbText = "";
  mode = MODE_KEYBOARD;
  drawKeyboard();
}

void keyboardTouch(int x, int y) {
  if (y < KB_Y0 || x < KB_X0) return;
  int col = (x - KB_X0) / KB_W, row = (y - KB_Y0) / KB_H;
  if (col > 5 || row > 4) return;
  int idx = row * 6 + col;
  if (idx < 26) {
    if (kbText.length() < 5) { kbText += (char)('A' + idx); drawKbText(); }
  } else if (idx == 26) {                       // DEL
    if (kbText.length() > 0) { kbText.remove(kbText.length() - 1); drawKbText(); }
  } else if (idx == 27) {                       // CLR
    kbText = ""; drawKbText();
  } else if (idx == 28) {                       // ESC
    closeKeyboard();
  } else {                                      // OK
    if (kbText.length() > 0) {
      setTicker(kbTile, kbText);
      char key[4]; snprintf(key, sizeof key, "s%d", kbTile);
      prefs.putString(key, kbText);
    }
    closeKeyboard();
  }
}

#if !DEMO_MODE
// ---------------- ZIP code keypad (tap the weather card) ----------------
extern uint32_t settingsTouchMs;                           // (defined with the Settings screen, below)
String zipText, zipNote, zipNote2;
bool zipNoteBad = false;
const char* ZP_LABELS[12] = {"1","2","3","4","5","6","7","8","9","DEL","0","OK"};
const int ZP_X0 = 20, ZP_Y0 = 72, ZP_W = 94, ZP_H = 40;     // 3 columns x 4 rows

void drawZipText() {
  gfx.fillRoundRect(6, 6, 222, 34, 8, P.panel);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(ML_DATUM);
  gfx.drawString(zipText + "_", 16, 23);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MR_DATUM);
  gfx.drawString("ZIP code", 218, 23);
}

void drawZipNote() {
  gfx.fillRect(0, 44, 320, 26, P.bg);
  useSmall();
  gfx.setTextColor(zipNoteBad ? P.down : P.muted);
  gfx.setTextDatum(ML_DATUM);
  gfx.drawString(fitText(zipNote, 300), 16, zipNote2.length() ? 51 : 56);
  if (zipNote2.length()) {
    gfx.setTextColor(P.muted);
    gfx.drawString(fitText(zipNote2, 300), 16, 63);
  }
}

void drawZipKey(int i) {
  int kx = ZP_X0 + (i % 3) * ZP_W, ky = ZP_Y0 + (i / 3) * ZP_H;
  uint16_t fill = P.panel, txt = P.text;
  if (i == 11) { fill = P.up; txt = P.bg; }
  if (i == 9) { txt = P.down; }
  gfx.fillRoundRect(kx + 2, ky + 2, ZP_W - 4, ZP_H - 4, 6, fill);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(txt);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString(ZP_LABELS[i], kx + ZP_W / 2, ky + ZP_H / 2 - 2);
}

void drawZip() {
  gfx.fillScreen(P.bg);
  drawZipText();
  gfx.fillRoundRect(234, 6, 80, 34, 8, P.panel);              // ESC button
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.down);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("ESC", 274, 21);
  drawZipNote();
  for (int i = 0; i < 12; i++) drawZipKey(i);
}

void openZip() {
  zipText = "";
  zipNoteBad = false;
  if (cfgLoc[0]) {
    zipNote = String("Now: ") + cfgLoc;                          // the ZIP (or city) that is saved
    if (cfgPlace[0] && strcmp(cfgPlace, cfgLoc) != 0) zipNote += String("  ") + cfgPlace;
  } else zipNote = "No ZIP saved yet";
  zipNote2 = "";
  if (wxModelT > -900) {                                       // where the temperature comes from, so it can be compared
    char u = cfgF ? 'F' : 'C';
    zipNote2 = wxSrc[0] ? String("Temp: station ") + wxSrc + " " + wx.temp + u + ", forecast model " + wxModelT + u
                        : String("Temp: forecast model ") + wx.temp + u;
  }
  mode = MODE_ZIP;
  settingsTouchMs = millis();
  drawZip();
}

void zipTouch(int x, int y) {
  if (y < 42 && x >= 234) { mode = MODE_MAIN; redrawAll(); return; }   // ESC
  if (y < ZP_Y0 || x < ZP_X0) return;
  int col = (x - ZP_X0) / ZP_W, row = (y - ZP_Y0) / ZP_H;
  if (col > 2 || row > 3) return;
  int idx = row * 3 + col;
  if (idx == 9) {                                             // DEL
    if (zipText.length() > 0) { zipText.remove(zipText.length() - 1); drawZipText(); }
  } else if (idx != 11) {                                     // a digit
    if (zipText.length() < 5) { zipText += (char)(idx == 10 ? '0' : '1' + idx); drawZipText(); }
  } else {                                                    // OK
    if (zipText.length() != 5) { zipNote = "Type all 5 digits"; zipNoteBad = true; drawZipNote(); return; }
    zipNote = "Looking up..."; zipNoteBad = false; drawZipNote();
    char oldLoc[40], oldCC[3], oldPlace[24];
    strlcpy(oldLoc, cfgLoc, sizeof oldLoc); strlcpy(oldCC, cfgCC, sizeof oldCC); strlcpy(oldPlace, cfgPlace, sizeof oldPlace);
    strlcpy(cfgLoc, zipText.c_str(), sizeof cfgLoc);
    strlcpy(cfgCC, "US", sizeof cfgCC);
    cfgPlace[0] = 0;
    bool wifiOk = (WiFi.status() == WL_CONNECTED);
    bool ok = wifiOk && resolveLocation();
    if (!ok) {                                                // keep what was there before
      strlcpy(cfgLoc, oldLoc, sizeof cfgLoc); strlcpy(cfgCC, oldCC, sizeof cfgCC); strlcpy(cfgPlace, oldPlace, sizeof cfgPlace);
      zipNote = wifiOk ? "ZIP not found. Try again." : "No WiFi. Try again later."; zipNoteBad = true; drawZipNote();
      return;
    }
    prefs.putString("loc", cfgLoc);
    prefs.putString("cc", cfgCC);
    fetchWeather();
    mode = MODE_MAIN;
    redrawAll();
  }
}
#endif

// ---------------- backlight (brightness setting) ----------------
void initBacklight() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(BACKLIGHT, 5000, 8);
#else
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BACKLIGHT, 0);
#endif
}

void setBacklight(int pct) {
  int duty = constrain(pct, 5, 100) * 255 / 100;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(BACKLIGHT, duty);
#else
  ledcWrite(0, duty);
#endif
}

// ---------------- settings screen ----------------
const int ST_Y0 = 36, ST_H = 26, ST_GAP = 2;     // first row, row height, gap
const int ST_ROWS = 7;
const char* ST_LABELS[ST_ROWS] = {"WiFi & accounts", "Customize layout", "Brightness", "Clock format", "Score rotation", "Stock refresh", "Color scheme"};

void drawLdrHint(int y) {                                  // small live number next to "Brightness" in Settings
  gfx.fillRect(112, y + 4, 62, ST_H - 8, P.panel);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(ML_DATUM);
  gfx.drawString("light " + String(ldrRead()), 114, y + ST_H / 2);
}

String settingValue(int row) {
  switch (row) {
    case 2: return briIdx >= BRI_N ? String("Auto") : String((int)BRI_OPTS[briIdx]) + "%";
    case 3: return use24h ? "24-hour" : "12-hour";
    case 4: return SCORE_LBL[scoreIdx];
    case 5: return STOCK_LBL[stockIdx];
    case 6: return SCHEME_LBL[cfgScheme];
  }
  return "";
}

void drawSettingsRow(int r) {
  int y = ST_Y0 + r * (ST_H + ST_GAP);
  gfx.fillRoundRect(8, y, 304, ST_H, 8, P.panel);

  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(ST_LABELS[r], 16, y + ST_H / 2 + 6);
  if (r == 2) drawLdrHint(y);

  if (r < 2) {
    useSmall();
    gfx.setTextColor(P.muted);
    gfx.setTextDatum(MR_DATUM);
#if !DEMO_MODE
    if (r == 0) {                                // opens the phone setup page
      gfx.drawString("Set up from your phone", 292, y + ST_H / 2);
      gfx.drawLine(298, y + ST_H / 2 - 5, 302, y + ST_H / 2, P.muted);
      gfx.drawLine(302, y + ST_H / 2, 298, y + ST_H / 2 + 5, P.muted);
      return;
    }
#else
    if (r == 0) { gfx.drawString("Live mode only", 304, y + ST_H / 2); return; }
#endif
    gfx.drawString("Choose tiles", 292, y + ST_H / 2);   // opens the Customize screen
    gfx.drawLine(298, y + ST_H / 2 - 5, 302, y + ST_H / 2, P.muted);
    gfx.drawLine(302, y + ST_H / 2, 298, y + ST_H / 2 + 5, P.muted);
    return;
  }
  // stepper:  <  value  >
  gfx.fillTriangle(192, y + ST_H / 2, 199, y + ST_H / 2 - 5, 199, y + ST_H / 2 + 5, P.muted);
  gfx.fillTriangle(296, y + ST_H / 2, 289, y + ST_H / 2 - 5, 289, y + ST_H / 2 + 5, P.muted);
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.accent);
  gfx.setTextDatum(C_BASELINE);
  gfx.drawString(settingValue(r), 244, y + ST_H / 2 + 6);
}

// ---- factory reset: a Reset button in the Settings header, then a confirm screen ----
void drawSettings();
bool resetAsk = false;                                      // the "Erase everything?" screen is showing (still MODE_SETTINGS)
uint32_t resetShownAt = 0;
const int RS_BTN_X = 232, RS_BTN_Y = 6, RS_BTN_W = 80, RS_BTN_H = 24;
const int UP_BTN_X = 140, UP_BTN_W = 86;                    // "Update" button, left of Reset
bool updAvail = false;                                      // a check found a newer version (the button turns bright)
const int RS_CAN_X = 16, RS_ERA_X = 168, RS_BTN2_Y = 170, RS_BTN2_W = 136, RS_BTN2_H = 44;

void drawResetConfirm() {
  resetAsk = true;
  resetShownAt = millis();
  gfx.fillScreen(P.bg);
  gfx.fillTriangle(12, 18, 20, 10, 20, 26, P.muted);        // back arrow = cancel
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Factory reset", 32, 27);
  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.text);
  gfx.drawString("Erase everything saved on this", 16, 74);
  gfx.drawString("clock: WiFi and accounts, your tile", 16, 96);
  gfx.drawString("choices and all settings?", 16, 118);
  gfx.setTextColor(P.muted);
  gfx.drawString("It restarts and shows the setup screen.", 16, 148);
  gfx.fillRoundRect(RS_CAN_X, RS_BTN2_Y, RS_BTN2_W, RS_BTN2_H, 10, P.panel);
  gfx.fillRoundRect(RS_ERA_X, RS_BTN2_Y, RS_BTN2_W, RS_BTN2_H, 10, P.down);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextDatum(MC_DATUM);
  gfx.setTextColor(P.text);
  gfx.drawString("Cancel", RS_CAN_X + RS_BTN2_W / 2, RS_BTN2_Y + RS_BTN2_H / 2);
  gfx.setTextColor(TFT_WHITE);
  gfx.drawString("Erase", RS_ERA_X + RS_BTN2_W / 2, RS_BTN2_Y + RS_BTN2_H / 2);
}

void doFactoryReset() {
  gfx.fillScreen(P.bg);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Resetting...", 160, 120);
  prefs.clear();                                            // every saved setting
#if !DEMO_MODE
  WiFi.disconnect(true, true);                              // and the WiFi login the chip remembers
#endif
  delay(1200);
  ESP.restart();                                            // no WiFi saved -> starts the phone setup (join "theBox")
}

void resetTouch(int x, int y) {
  if (y < 38 && x < 100) { resetAsk = false; drawSettings(); return; }          // back arrow
  if (y >= RS_BTN2_Y && y < RS_BTN2_Y + RS_BTN2_H) {
    if (x >= RS_CAN_X && x < RS_CAN_X + RS_BTN2_W) { resetAsk = false; drawSettings(); }
    else if (x >= RS_ERA_X && x < RS_ERA_X + RS_BTN2_W && millis() - resetShownAt > 600) doFactoryReset();
  }
}

void drawSettings() {
  resetAsk = false;
  gfx.fillScreen(P.bg);
  gfx.fillRoundRect(RS_BTN_X, RS_BTN_Y, RS_BTN_W, RS_BTN_H, 8, P.panel);   // Reset button
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Reset", RS_BTN_X + RS_BTN_W / 2, RS_BTN_Y + RS_BTN_H / 2 - 2);
#if !DEMO_MODE
  gfx.fillRoundRect(UP_BTN_X, RS_BTN_Y, UP_BTN_W, RS_BTN_H, 8, updAvail ? P.accent : P.panel);   // Update button
  gfx.setTextColor(updAvail ? P.bg : P.muted);
  gfx.drawString(updAvail ? "Update!" : "Update", UP_BTN_X + UP_BTN_W / 2, RS_BTN_Y + RS_BTN_H / 2 - 2);
#endif
  gfx.fillTriangle(12, 18, 20, 10, 20, 26, P.muted);          // back arrow
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Settings", 32, 27);
  for (int r = 0; r < ST_ROWS; r++) drawSettingsRow(r);
}

uint32_t settingsTouchMs = 0;                               // last tap in Settings: no tap for SETTINGS_IDLE_MS sends you back to the clock
const uint32_t SETTINGS_IDLE_MS = 20000UL;
const int SET_HIT_X = 176;                                  // WiFi & accounts and Customize layout only answer to taps on the right side

void openSettings() {
  mode = MODE_SETTINGS;
  settingsTouchMs = millis();
  drawSettings();
}

void settingsStep(int row, int dir) {
  switch (row) {
    case 2:                                                   // brightness (stops at the ends)
      briIdx = constrain(briIdx + dir, 0, BRI_N);           // the step after the highest % is Auto (light sensor)
      if (briIdx < BRI_N) setBacklight(BRI_OPTS[briIdx]);
      prefs.putUChar("briI", briIdx);
      break;
    case 3:                                                   // 12 / 24 hour
      use24h = !use24h;
      prefs.putBool("h24", use24h);
      break;
    case 4:                                                   // score rotation (wraps around)
      scoreIdx = (scoreIdx + dir + SCORE_N) % SCORE_N;
      scoreRotateMs = SCORE_OPTS[scoreIdx];
      prefs.putUChar("rotI", scoreIdx);
      break;
    case 5:                                                   // stock refresh (wraps around)
      stockIdx = (stockIdx + dir + STOCK_N) % STOCK_N;
      stockRefreshMs = STOCK_OPTS[stockIdx];
      prefs.putUChar("stkI", stockIdx);
      break;
    case 6:                                                   // colour scheme (wraps around)
      cfgScheme = (cfgScheme + dir + SCHEME_N) % SCHEME_N;
      prefs.putUChar("scheme", cfgScheme);
      setPalette(isDay);
      break;
  }
}

// ---------------- Customize layout screen: tap a spot on the little map, then pick what it shows ----------------
// lySel: 0-5 = the six tiles (row 1: 0-2, row 2: 3-5), 6 = the strip under the clock
int lySel = 0;
const int MAP_X = 6, MAP_Y = 44, MAP_W = 118, MAP_H = 97;
const int OPT_X = 132, OPT_W = 180, OPT_Y0 = 60, OPT_H = 22, OPT_GAP = 2;
const char* STRIP_LBL[3] = {"Calendar", "News headlines", "Hidden"};

void mapTileRect(int t, int* x, int* y, int* w, int* h) {
  *x = 10 + (t % 3) * 38; *y = (t < 3) ? 86 : 113; *w = 34; *h = 24;
}

void drawMapTile(int t) {
  int x, y, w, h;
  mapTileRect(t, &x, &y, &w, &h);
  gfx.fillRoundRect(x, y, w, h, 5, P.panel);
  if (lySel == t) { gfx.drawRoundRect(x, y, w, h, 5, P.accent); gfx.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, P.accent); }
  char lab[8];
  switch (cfgType[t]) {
    case TT_STOCK: snprintf(lab, sizeof lab, "%s", stocks[t].sym); break;
    case TT_SUN:   snprintf(lab, sizeof lab, "SUN"); break;
    case TT_AIR:   snprintf(lab, sizeof lab, "AQI"); break;
    case TT_WORLD: snprintf(lab, sizeof lab, "%.5s", WORLD[cfgCity[t] < WORLD_N ? cfgCity[t] : 0].name); break;
    default: {
      int hi = (cfgSlot[t] > 0 && cfgSlot[t] <= ALT_N) ? cfgSlot[t] - 1 : 6 + (t % 3);
      snprintf(lab, sizeof lab, "%s", ALTS[hi].name);
    }
  }
  useSmall();
  gfx.setTextDatum(MC_DATUM);
  gfx.setTextColor(P.text);
  gfx.drawString(lab, x + w / 2, y + h / 2);
}

void drawMap() {
  gfx.fillRoundRect(MAP_X, MAP_Y, MAP_W, MAP_H, 8, P.bg);
  gfx.drawRoundRect(MAP_X, MAP_Y, MAP_W, MAP_H, 8, P.panel);
  useSmall();
  gfx.setTextDatum(MC_DATUM);
  gfx.setTextColor(P.muted);
  gfx.fillRoundRect(10, 48, 62, 18, 5, P.panel);
  gfx.drawString("Clock", 41, 57);
  gfx.fillRoundRect(75, 48, 45, 31, 5, P.panel);
  gfx.drawString("WEATHER", 97, 63);
  gfx.fillRoundRect(10, 69, 62, 10, 5, P.panel);                  // the strip
  if (lySel == 6) { gfx.drawRoundRect(10, 69, 62, 10, 5, P.accent); gfx.drawRoundRect(9, 68, 64, 12, 6, P.accent); }
  for (int t = 0; t < 6; t++) drawMapTile(t);
  gfx.setTextDatum(TL_DATUM);
  gfx.setTextColor(P.muted);
  gfx.drawString("Clock and weather", 6, 148);
  gfx.drawString("stay fixed. Tap a", 6, 158);
  gfx.drawString("spot to change it.", 6, 168);
}

// the choice rows under the options (league, off-season fill, city, ticker)
int layoutExtraRows(int t) {
  if (t >= 6) return 0;
  switch (cfgType[t]) {
    case TT_SPORTS: return 2;
    case TT_STOCK:  return 1;
    case TT_WORLD:  return 1;
  }
  return 0;
}

String layoutExtraLabel(int t, int e) {
  if (cfgType[t] == TT_SPORTS) return e == 0 ? "League" : "Alternate";
  if (cfgType[t] == TT_STOCK) return "Ticker";
  return "City";
}

String layoutExtraValue(int t, int e) {
  switch (cfgType[t]) {
    case TT_SPORTS:
      if (e == 0) return ALTS[(cfgSlot[t] > 0 && cfgSlot[t] <= ALT_N) ? cfgSlot[t] - 1 : 6 + (t % 3)].name;
      return cfgAlt[t] ? String("Show ") + ALTS[cfgAlt[t] - 1].name : String("Countdown");
    case TT_STOCK: return String(stocks[t].sym);
    case TT_WORLD: return WORLD[cfgCity[t] < WORLD_N ? cfgCity[t] : 0].name;
  }
  return "";
}

int extraRowY(int nOpts, int e) { return OPT_Y0 + nOpts * (OPT_H + OPT_GAP) + 4 + e * (OPT_H + OPT_GAP); }

void drawExtraRow(int t, int e) {
  int y = extraRowY(TT_N, e);
  gfx.fillRoundRect(OPT_X, y, OPT_W, OPT_H, 7, P.panel);
  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(L_BASELINE);
  String lbl = layoutExtraLabel(t, e);
  if (gfx.textWidth(lbl) > 76) { useSmall(); gfx.setTextDatum(ML_DATUM); gfx.drawString(lbl, OPT_X + 8, y + 12); }   // never run into the arrow
  else gfx.drawString(lbl, OPT_X + 8, y + 16);
  String v = layoutExtraValue(t, e);
  bool ticker = (cfgType[t] == TT_STOCK);
  if (!ticker) {
    gfx.fillTriangle(OPT_X + 88, y + 11, OPT_X + 95, y + 6, OPT_X + 95, y + 16, P.muted);
    gfx.fillTriangle(OPT_X + 172, y + 11, OPT_X + 165, y + 6, OPT_X + 165, y + 16, P.muted);
  }
  useFree(&FreeSansBold9pt7b);
  if (gfx.textWidth(v) > 62) useSmall();
  gfx.setTextColor(P.accent);
  gfx.setTextDatum(ticker ? MR_DATUM : MC_DATUM);
  if (ticker) gfx.drawString(v + "  >", OPT_X + OPT_W - 10, y + 12);
  else gfx.drawString(v, OPT_X + 130, y + 12);
}

void drawOptionRow(int r) {                                       // option r of the selected spot
  bool strip = (lySel == 6);
  int cur = strip ? cfgPill : cfgType[lySel];
  int y = OPT_Y0 + r * (OPT_H + OPT_GAP);
  gfx.fillRoundRect(OPT_X, y, OPT_W, OPT_H, 7, P.panel);
  if (cur == r) { gfx.drawRoundRect(OPT_X, y, OPT_W, OPT_H, 7, P.accent); gfx.drawRoundRect(OPT_X + 1, y + 1, OPT_W - 2, OPT_H - 2, 6, P.accent); }
  gfx.drawCircle(OPT_X + 14, y + OPT_H / 2, 5, cur == r ? P.accent : P.muted);
  if (cur == r) gfx.fillCircle(OPT_X + 14, y + OPT_H / 2, 2, P.accent);
  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString(strip ? STRIP_LBL[r] : TYPE_LBL[r], OPT_X + 28, y + 16);
  if (!strip && r == TT_STOCK && !cfgKey[0]) {                    // stocks need a free Finnhub key
    useSmall();
    gfx.setTextColor(P.accent);
    gfx.setTextDatum(MR_DATUM);
    gfx.drawString("NEEDS KEY", OPT_X + OPT_W - 8, y + OPT_H / 2);
  }
}

void drawLayoutPanel() {
  gfx.fillRect(OPT_X - 4, 38, 320 - (OPT_X - 4), 202, P.bg);
  bool strip = (lySel == 6);
  useFree(&FreeSansBold9pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  char head[28];
  if (strip) snprintf(head, sizeof head, "Strip under the clock");
  else snprintf(head, sizeof head, "Row %d - Tile %d", lySel / 3 + 1, lySel % 3 + 1);
  gfx.drawString(head, OPT_X, 54);
  int n = strip ? 3 : TT_N;
  for (int r = 0; r < n; r++) drawOptionRow(r);
  if (!strip) for (int e = 0; e < layoutExtraRows(lySel); e++) drawExtraRow(lySel, e);
}

void drawLayout() {
  gfx.fillScreen(P.bg);
  gfx.fillTriangle(12, 18, 20, 10, 20, 26, P.muted);              // back arrow
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Customize layout", 32, 27);
  drawMap();
  drawLayoutPanel();
}

void openLayout() {
  for (int i = 0; i < 6; i++) prevType[i] = cfgType[i];
  lySel = 0;
  mode = MODE_LAYOUT;
  drawLayout();
}

// apply what was changed: tiles pick up their new widget right away
void applyLayout() {
  for (int i = 0; i < 6; i++) {
    if (cfgType[i] != prevType[i]) {
      if (cfgType[i] == TT_STOCK) {
        char k[4]; snprintf(k, sizeof k, "s%d", i);
        setTicker(i, prefs.getString(k, DEF_TICK[i]));
      }
      leagues[i].n = 0; leagues[i].idx = 0; leagues[i].last = 0; leagues[i].nextFetch = 0;
    }
    prevType[i] = cfgType[i];
  }
#if !DEMO_MODE
  for (int i = 0; i < 6; i++) if (cfgType[i] == TT_SPORTS) updateSeason(i);
#endif
  aqiNext = 0;
  layoutDirty = false;
}

void saveTile(int t) {
  char k[8];
  snprintf(k, sizeof k, "ty%d", t);   prefs.putUChar(k, cfgType[t]);
  snprintf(k, sizeof k, "slot%d", t); prefs.putUChar(k, cfgSlot[t]);
  snprintf(k, sizeof k, "alt%d", t);  prefs.putUChar(k, cfgAlt[t]);
  snprintf(k, sizeof k, "wc%d", t);   prefs.putUChar(k, cfgCity[t]);
}

void layoutStepExtra(int t, int e, int dir) {
  if (cfgType[t] == TT_SPORTS) {
    if (e == 0) {
      int hi = (cfgSlot[t] > 0 && cfgSlot[t] <= ALT_N) ? cfgSlot[t] - 1 : 6 + (t % 3);
      cfgSlot[t] = (hi + dir + ALT_N) % ALT_N + 1;
    } else {
      cfgAlt[t] = (cfgAlt[t] + dir + ALT_N + 1) % (ALT_N + 1);
    }
  } else if (cfgType[t] == TT_WORLD) {
    cfgCity[t] = (cfgCity[t] + dir + WORLD_N) % WORLD_N;
  }
  saveTile(t);
}

void layoutTouch(int x, int y) {
  if (y < 38) {                                                   // back arrow / title -> settings
    if (x < 130) { applyLayout(); openSettings(); }
    return;
  }
  if (x < OPT_X - 4) {                                            // the map: pick a spot
    int pick = -1;
    for (int t = 0; t < 6; t++) {
      int rx, ry, rw, rh;
      mapTileRect(t, &rx, &ry, &rw, &rh);
      if (x >= rx - 1 && x < rx + rw + 1 && y >= ry - 1 && y < ry + rh + 1) pick = t;
    }
    if (pick < 0 && x >= 9 && x < 74 && y >= 68 && y < 81) pick = 6;   // the strip: just the pill itself, one pixel of slack, so the Clock box above it is not picked
    if (pick >= 0 && pick != lySel) {
      int old = lySel;
      lySel = pick;
      if (old < 6) drawMapTile(old);
      if (lySel < 6) drawMapTile(lySel);
      else { gfx.drawRoundRect(10, 69, 62, 10, 5, P.accent); gfx.drawRoundRect(9, 68, 64, 12, 6, P.accent); }
      if (old == 6) { gfx.fillRoundRect(9, 68, 64, 12, 6, P.bg); gfx.fillRoundRect(10, 69, 62, 10, 5, P.panel); }
      drawLayoutPanel();
    }
    return;
  }
  bool strip = (lySel == 6);
  int nOpts = strip ? 3 : TT_N;
  int r = (y - OPT_Y0) / (OPT_H + OPT_GAP);
  if (y >= OPT_Y0 && r < nOpts) {                                 // choose an option
    if (strip) {
      if (cfgPill != r) { cfgPill = r; prefs.putUChar("pill", cfgPill); pillRefresh = true; }
    } else if (cfgType[lySel] != r) {
      cfgType[lySel] = r;
      saveTile(lySel);
      layoutDirty = true;
      drawMapTile(lySel);
    }
    drawLayoutPanel();
    return;
  }
  if (!strip) {                                                   // league / city / ticker rows
    for (int e = 0; e < layoutExtraRows(lySel); e++) {
      int ey = extraRowY(TT_N, e);
      if (y >= ey && y < ey + OPT_H) {
        if (cfgType[lySel] == TT_STOCK) {                         // ticker -> keyboard, then back here
          kbFromLayout = true;
          openKeyboard(lySel);
          return;
        }
        int dir = 0;
        if (x >= OPT_X + 80 && x < OPT_X + 110) dir = -1;         // left arrow
        else if (x >= OPT_X + 150) dir = +1;                      // right arrow
        if (dir) {
          layoutStepExtra(lySel, e, dir);
          drawExtraRow(lySel, e);
          drawMapTile(lySel);
        }
        return;
      }
    }
  }
}

#if !DEMO_MODE
// ---------------- online software update: the clock looks for a newer version on the web and installs it itself ----------------
// version.txt  (4 lines): build number, version name, MD5 of firmware.bin, one line about what is new.
// firmware.bin: the compiled sketch. Nothing on the clock changes unless the whole file arrives and checks out.
enum { UP_HOME, UP_NEWEST, UP_FOUND, UP_FAIL };
int upState = UP_HOME;
int upBuild = 0;
String upName, upMd5, upNotes, upMsg;
const int UP_B_X = 50, UP_B_Y = 166, UP_B_W = 220, UP_B_H = 38;   // the big button on the update screen

bool upUrlSet() { return strlen(UPDATE_BASE_URL) > 0 && !strstr(UPDATE_BASE_URL, "YOUR_"); }

bool upFetchInfo() {                                         // true = version.txt was read (upBuild, upName, upMd5, upNotes set)
  upMsg = "";
  if (!upUrlSet()) { upMsg = "Updates are not set up for this clock."; return false; }
  if (WiFi.status() != WL_CONNECTED) { upMsg = "The clock is not connected to WiFi."; return false; }
  WiFiClientSecure client;
  client.setInsecure();                                      // same as the other web lookups; the file is also checked by its MD5
  HTTPClient http;
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);     // GitHub passes release files on to another address
  http.setTimeout(10000);
  if (!http.begin(client, String(UPDATE_BASE_URL) + "version.txt")) { upMsg = "Could not start the check."; return false; }
  int code = http.GET();
  if (code != 200) {
    upMsg = code < 0 ? String("Could not reach the update server.") : "The update server answered " + String(code) + ".";
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();
  String ln[4];
  int n = 0, st = 0;
  while (n < 4 && st <= (int)body.length()) {
    int e = body.indexOf('\n', st);
    if (e < 0) e = body.length();
    ln[n] = body.substring(st, e);
    ln[n].trim();
    n++;
    st = e + 1;
  }
  int b = ln[0].toInt();
  if (b <= 0) { upMsg = "The update information was not readable."; return false; }
  upBuild = b;
  upName  = ln[1].length() ? ln[1] : String(b);
  upMd5   = ln[2];
  upNotes = ln[3];
  return true;
}

void drawUpdate() {
  gfx.fillScreen(P.bg);
  gfx.fillTriangle(12, 18, 20, 10, 20, 26, P.muted);          // back arrow
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Software update", 32, 27);

  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.muted);
  gfx.drawString("Installed: version " FW_VERSION, 16, 62);
  gfx.setTextColor(P.text);
  const char* btn = "Check for updates";
  if (upState == UP_HOME) {
    gfx.drawString("Tap the button to look for a", 16, 96);
    gfx.drawString("newer version of the clock's software.", 16, 118);
  } else if (upState == UP_NEWEST) {
    gfx.setTextColor(P.up);
    gfx.drawString("You have the newest version.", 16, 96);
    btn = "Check again";
  } else if (upState == UP_FOUND) {
    gfx.drawString("A new version is ready:", 16, 96);
    useFree(&FreeSansBold12pt7b);
    gfx.setTextColor(P.accent);
    gfx.drawString("Version " + upName, 16, 124);
    if (upNotes.length()) {
      useSmall();
      gfx.setTextColor(P.muted);
      gfx.drawString(fitText(upNotes, 290), 16, 144);
    }
    btn = "Install now";
  } else {
    gfx.setTextColor(P.down);
    gfx.drawString("Could not check or install.", 16, 96);
    useSmall();
    gfx.setTextColor(P.muted);
    gfx.drawString(fitText(upMsg, 290), 16, 118);
    btn = "Try again";
  }
  gfx.fillRoundRect(UP_B_X, UP_B_Y, UP_B_W, UP_B_H, 10, P.accent);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.bg);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString(btn, UP_B_X + UP_B_W / 2, UP_B_Y + UP_B_H / 2 - 2);   // -2: this font sits a little low when centred
  useSmall();
  gfx.setTextColor(P.muted);
  if (upState == UP_FOUND) gfx.drawString("Takes about a minute. Your settings are kept.", 160, 228);
  else if (WiFi.status() != WL_CONNECTED) gfx.drawString("Needs your home WiFi. Your settings are kept.", 160, 228);
}

void openUpdate() {
  mode = MODE_UPDATE;
  settingsTouchMs = millis();
  upState = (updAvail && upBuild > FW_BUILD) ? UP_FOUND : UP_HOME;
  drawUpdate();
}

void upCheck() {
  gfx.fillRect(0, 72, 320, UP_B_Y - 76, P.bg);                // wipe the whole text area (the old lines reach above y 86)
  useFree(&FreeSans9pt7b);
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(L_BASELINE);
  gfx.drawString("Checking...", 16, 96);
  if (!upFetchInfo()) upState = UP_FAIL;
  else if (upBuild > FW_BUILD) { upState = UP_FOUND; updAvail = true; }
  else { upState = UP_NEWEST; updAvail = false; }
  drawUpdate();
}

void upInstall() {
  gfx.fillScreen(P.bg);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Installing update...", 160, 100);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.drawString("Please don't unplug the clock", 160, 135);
  updBarPct = -1;
  drawUpdateBar(0);

  String err;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setTimeout(15000);
  if (WiFi.status() != WL_CONNECTED) err = "The clock is not connected to WiFi.";
  else if (!http.begin(client, String(UPDATE_BASE_URL) + "firmware.bin")) err = "Could not start the download.";
  else {
    int code = http.GET();
    int total = http.getSize();
    if (code != 200) err = code < 0 ? String("Could not reach the update server.") : "The update file was not found (" + String(code) + ").";
    else if (total <= 0) err = "The update file has no size.";
    else if (!Update.begin(total)) err = String("Not enough room: ") + Update.errorString();
    else {
      if (upMd5.length() == 32) Update.setMD5(upMd5.c_str());
      WiFiClient* stream = http.getStreamPtr();
      uint8_t buf[1024];
      int done = 0;
      uint32_t lastData = millis();
      while (done < total) {
        size_t avail = stream->available();
        if (avail) {
          size_t n = stream->readBytes(buf, avail < sizeof buf ? avail : sizeof buf);
          if (Update.write(buf, n) != n) { err = Update.errorString(); break; }
          done += (int)n;
          lastData = millis();
          drawUpdateBar((int)((int64_t)done * 100 / total));
        } else {
          if (!http.connected()) { err = "The download was cut off."; break; }
          if (millis() - lastData > 15000) { err = "The download stalled."; break; }
          delay(2);
        }
      }
      if (!err.length() && done != total) err = "The download was incomplete.";
      if (!err.length() && !Update.end(true)) err = Update.errorString();
      if (err.length()) Update.abort();
    }
  }
  http.end();

  if (err.length()) {
    Serial.printf("Update: failed (%s)\n", err.c_str());
    upMsg = err;
    upState = UP_FAIL;
    drawUpdate();
    return;
  }
  drawUpdateBar(100);
  gfx.fillScreen(P.bg);
  useFree(&FreeSansBold12pt7b);
  gfx.setTextColor(P.text);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Updated!", 160, 105);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.drawString("The clock is restarting...", 160, 140);
  delay(1500);
  ESP.restart();
}

void updateTouch(int x, int y) {
  if (y < 38 && x < 100) { mode = MODE_SETTINGS; settingsTouchMs = millis(); drawSettings(); return; }   // back arrow -> Settings
  if (x >= UP_B_X && x < UP_B_X + UP_B_W && y >= UP_B_Y && y < UP_B_Y + UP_B_H) {
    if (upState == UP_FOUND) upInstall();
    else upCheck();
  }
}
#endif

void settingsTouch(int x, int y) {
  if (resetAsk) { resetTouch(x, y); return; }
  if (y < ST_Y0) {                                            // back arrow / title -> main screen
    if (x < 100) { mode = MODE_MAIN; redrawAll(); }
    else if (x >= RS_BTN_X) drawResetConfirm();               // Reset button -> "Erase everything?"
#if !DEMO_MODE
    else if (x >= UP_BTN_X && x < UP_BTN_X + UP_BTN_W) openUpdate();   // Update button -> software update screen
#endif
    return;
  }
  int r = (y - ST_Y0) / (ST_H + ST_GAP);
#if !DEMO_MODE
  if (r == 0) { if (x >= SET_HIT_X) startSetup(); return; }   // WiFi & accounts -> phone setup (right side only)
#endif
  if (r == 1) { if (x >= SET_HIT_X) openLayout(); return; }   // Customize layout (right side only)
  if (r < 2 || r >= ST_ROWS) return;                          // other rows are steppers below
  if (x >= 170 && x <= 222)      settingsStep(r, -1);         // left arrow
  else if (x >= 266)             settingsStep(r, +1);         // right arrow
  else return;
  if (r == 6) drawSettings();                                 // colours changed: repaint the whole screen
  else drawSettingsRow(r);
}

// ---------------- main-screen touch ----------------
void mainTouch(int x, int y) {
  if ((y >= ROW2_Y && y < ROW2_Y + ROW2_H) || (y >= ROW3_Y && y < ROW3_Y + ROW3_H)) {   // a tile
    int i = constrain((x - TILE_X0) / (TILE_W + TILE_GAP), 0, 2) + (y >= ROW3_Y ? 3 : 0);
    if (cfgType[i] == TT_STOCK) {                           // stock tile -> keyboard
      openKeyboard(i);
    } else if (cfgType[i] == TT_SPORTS) {                   // sports tile -> next game
      if (leagues[i].n > 1) {
        leagues[i].idx = (leagues[i].idx + 1) % leagues[i].n;
        leagues[i].last = millis();
        drawSport(i);
      }
    } else if (cfgType[i] == TT_WORLD) {                    // world clock -> next city
      cfgCity[i] = (cfgCity[i] + 1) % WORLD_N;
      char k[8]; snprintf(k, sizeof k, "wc%d", i);
      prefs.putUChar(k, cfgCity[i]);
      drawWorld(i);
    }
  } else if (x >= WX && y < ROW1_Y + ROW1_H) {              // weather card
    bool gearZone = (x >= WX + WW - 34 && y >= ROW1_Y + ROW1_H - 30);
    if (gearZone) {                                         // gear -> Settings
      openSettings();
    }
#if DEMO_MODE
    else {                                                  // demo only: cycle the weather icon
      wx.cond = (wx.cond + 1) % 6;
      drawWeather();
    }
#else
    else {                                                  // anywhere else on the card -> the ZIP code keypad
      openZip();
    }
#endif
  } else if (x < PAD + LEFT_W && y >= PILL_Y - 4 && y < PILL_Y + PILL_H + 4) {   // pill -> next item
#if !DEMO_MODE
    if (calN && cal[calIdx].kind == 3 && newsN > 0) {       // news headline -> the reader screen
      openNews(atoi(cal[calIdx].when) - 1);
      return;
    }
#endif
    if (calN > 1) {
      calIdx = (calIdx + 1) % calN;
      drawPill();
    }
  }
#if DEMO_MODE
  else if (x < PAD + LEFT_W && y >= 28 && y < 76) {         // demo only: time taps
    demoOffset += 4 * 3600;                                 //   jump ahead 4 hours
    refreshTimeUI();
  }
#endif
}

void handleTouch() {
  static uint32_t lastTouchMs = 0;
  if (!ts.tirqTouched() || !ts.touched()) return;
  uint32_t now = millis();
  if (now - lastTouchMs < 250) return;
  lastTouchMs = now;
  settingsTouchMs = now;                                    // any tap counts as activity for the Settings / Customize / keyboard timeout

  TS_Point p = ts.getPoint();
  int x = constrain(map(p.x, 200, 3700, 0, 319), 0, 319);
  int y = constrain(map(p.y, 240, 3800, 0, 239), 0, 239);

  if (sleepMode) {                                          // any tap wakes the screen for a minute
    wakeUntil = millis() + SLEEP_WAKE_MS;
    exitSleep();
  }
  else if (mode == MODE_KEYBOARD) keyboardTouch(x, y);
  else if (mode == MODE_SETTINGS) { settingsTouchMs = millis(); settingsTouch(x, y); }
#if !DEMO_MODE
  else if (mode == MODE_SETUP) setupTouch(x, y);
#endif
  else if (mode == MODE_LAYOUT) layoutTouch(x, y);
#if !DEMO_MODE
  else if (mode == MODE_NEWS) newsTouch(x, y);
  else if (mode == MODE_UPDATE) updateTouch(x, y);
  else if (mode == MODE_ZIP) zipTouch(x, y);
#endif
  else mainTouch(x, y);

  uint32_t t = millis();                                    // wait for finger lift (max 400 ms)
  while (ts.touched() && millis() - t < 400) delay(5);
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  pinMode(BACKLIGHT, OUTPUT);
  digitalWrite(BACKLIGHT, HIGH);

  gfx.init();
  gfx.setRotation(1);

  touchSPI.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  ts.begin(touchSPI);
  ts.setRotation(1);

  prefs.begin("dash", false);
#if !DEMO_MODE
  loadConfig();
#endif
  loadLayout();
  for (int i = 0; i < 6; i++) prevType[i] = cfgType[i];
  scoreIdx = constrain((int)prefs.getUChar("rotI", 1), 0, SCORE_N - 1);
  stockIdx = constrain((int)prefs.getUChar("stkI", 2), 0, STOCK_N - 1);
  briIdx   = constrain((int)prefs.getUChar("briI", BRI_N - 1), 0, BRI_N);
  use24h   = prefs.getBool("h24", false);
  cfgScheme = constrain((int)prefs.getUChar("scheme", 0), 0, SCHEME_N - 1);
  scoreRotateMs  = SCORE_OPTS[scoreIdx];
  stockRefreshMs = STOCK_OPTS[stockIdx];
  initBacklight();
  setBacklight(briIdx < BRI_N ? BRI_OPTS[briIdx] : 100);
  for (int i = 0; i < 6; i++) {
    char key[4]; snprintf(key, sizeof key, "s%d", i);
    setTicker(i, prefs.getString(key, DEF_TICK[i]));
  }

#if !DEMO_MODE
  if (!hasWifiCreds()) { startSetup(); return; }          // first run: no WiFi saved yet
  // status text while we connect (night palette until the real time is known)
  setPalette(false);
  gfx.fillScreen(P.bg);
  useSmall();
  gfx.setTextColor(P.muted);
  gfx.setTextDatum(MC_DATUM);
  gfx.drawString("Connecting to WiFi...", 160, 120);

  WiFi.mode(WIFI_STA);
  WiFi.begin(cfgSsid, cfgPass);
  WiFi.setSleep(false);                                   // flicker test: radio stays awake, so no 100 ms beacon current spikes
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(200);
  Serial.println(WiFi.status() == WL_CONNECTED ? "WiFi connected" : "WiFi failed (will keep retrying)");

  configTzTime(cfgTz, "pool.ntp.org", "time.nist.gov");   // re-syncs by itself about hourly
  t0 = millis();
  while (!timeValid() && millis() - t0 < 10000) delay(200);
#endif

  tm n = nowTime();
  setPalette(timeValid() && isDaytime(n));
  lastMinute = n.tm_min;
#if !DEMO_MODE
  rebuildPill();
#endif
  redrawAll();
}

void loop() {
#if !DEMO_MODE
  if (mode == MODE_SETUP) {                       // phone setup page is running
    dns.processNextRequest();
    web.handleClient();
    handleTouch();
    if (setupRestartAt && millis() > setupRestartAt) ESP.restart();
    return;
  }
#endif
  handleTouch();
  lightTick();
  if ((mode == MODE_SETTINGS || mode == MODE_LAYOUT || mode == MODE_KEYBOARD || mode == MODE_ZIP) && millis() - settingsTouchMs > SETTINGS_IDLE_MS) {   // nobody touching Settings, Customize or the keyboard: back to the clock
    if (mode == MODE_LAYOUT || (mode == MODE_KEYBOARD && kbFromLayout)) applyLayout();   // keep the tile choices made so far
    kbFromLayout = false;
    resetAsk = false;
    mode = MODE_MAIN;
    redrawAll();
    return;
  }
#if !DEMO_MODE
  if (mode == MODE_UPDATE && millis() - settingsTouchMs > 60000UL) { mode = MODE_MAIN; redrawAll(); return; }   // update screen left alone for a minute
#endif
  if (mode == MODE_SETTINGS && !resetAsk) {       // keep the light reading in Settings live
    static uint32_t lastLdr = 0;
    if (millis() - lastLdr > 400) { lastLdr = millis(); drawLdrHint(ST_Y0 + 2 * (ST_H + ST_GAP)); }
  }
#if !DEMO_MODE
  if (mode == MODE_NEWS) { newsReaderTick(); return; }
#endif
  if (mode != MODE_MAIN) return;

#if !DEMO_MODE
  static uint32_t lastWifiTry = 0;                // keep trying if WiFi drops
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiTry > 30000) {
    lastWifiTry = millis();
    WiFi.reconnect();
  }

  static bool wasValid = false;                   // first time NTP has set the clock
  if (!wasValid && timeValid()) {
    wasValid = true;
    refreshTimeUI();
    redrawAll();
  }
#endif

#if !DEMO_MODE
  static uint32_t nextWeather = 0;                // live weather, first fetch right away
  if (WiFi.status() == WL_CONNECTED && millis() >= nextWeather) {
    bool ok = fetchWeather();
    nextWeather = millis() + (ok ? WX_REFRESH_MS : 60000UL);   // retry in a minute if it failed
    if (ok) drawWeather();
  }
#endif

#if !DEMO_MODE
  static uint32_t nextUpCheck = 0;                // quietly look for a newer version: 2.5 minutes after power-up, then once a day
  if (!nextUpCheck) nextUpCheck = millis() + 150000UL;
  if (millis() >= nextUpCheck && WiFi.status() == WL_CONNECTED && upUrlSet()) {
    bool ok = upFetchInfo();
    nextUpCheck = millis() + (ok ? 24UL * 3600UL * 1000UL : 3600UL * 1000UL);
    if (ok) updAvail = upBuild > FW_BUILD;
  }
#endif

#if !DEMO_MODE
  static int nextLeague = 0;                      // live scores, one league checked per pass
  if (cfgType[nextLeague] == TT_SPORTS && WiFi.status() == WL_CONNECTED && timeValid()) {
    updateSeason(nextLeague);                     // in season, or off-season (stand-in league / countdown)?
    League &L = leagues[nextLeague];
    if (millis() >= L.nextFetch) {
      if (L.off && !L.showPath) {                 // off-season countdown: nothing to fetch, just refresh daily
        L.n = 0;
        L.nextFetch = millis() + 3600000UL;
        if (L.nextFetch == 0) L.nextFetch = 1;
      } else {
        bool ok = fetchLeague(nextLeague);
        bool anyLive = false;
        for (int g = 0; g < L.n; g++) if (L.games[g].state == 1) anyLive = true;
        L.nextFetch = millis() + (!ok ? 60000UL : (anyLive ? 60000UL : 600000UL));   // 1 min if live or failed, else 10
        if (L.nextFetch == 0) L.nextFetch = 1;
      }
      drawSport(nextLeague);
    }
  }
  nextLeague = (nextLeague + 1) % 6;

  static int nextStock = 0;                       // live stock quotes, one stock checked per pass
  if (cfgType[nextStock] == TT_STOCK && cfgKey[0] && WiFi.status() == WL_CONNECTED && timeValid() && millis() >= stockNext[nextStock]) {
    int r = fetchStock(nextStock);
    uint32_t wait = stockRefreshMs;                // your Settings choice
    if (r == 1 && stocks[nextStock].stale && wait < 1800000UL) wait = 1800000UL;   // market closed: slow down
    if (r == 2) wait = 600000UL;                   // unknown ticker: wait for you to change it
    if (r == 0) wait = 30000UL;                    // network hiccup: try again soon
    stockNext[nextStock] = millis() + wait;
    if (stockNext[nextStock] == 0) stockNext[nextStock] = 1;
    drawStock(nextStock);
  }
  nextStock = (nextStock + 1) % 6;

  bool wantAir = false;                            // air quality: any tile showing it? refresh every 30 min
  for (int i = 0; i < 6; i++) if (cfgType[i] == TT_AIR) wantAir = true;
  if (wantAir && WiFi.status() == WL_CONNECTED && millis() >= aqiNext) {
    bool ok = fetchAir();
    aqiNext = millis() + (ok ? 1800000UL : 120000UL);
    if (aqiNext == 0) aqiNext = 1;
    for (int i = 0; i < 6; i++) if (cfgType[i] == TT_AIR) drawAir(i);
  }

  static uint32_t nextCal = 0, nextNews = 0;      // calendar every 15 min, news every 30 min
  if (pillRefresh) {                              // strip mode changed on the Customize screen
    pillRefresh = false;
    nextCal = 0; nextNews = 0;
    if (rebuildPill()) drawPill();
    else drawPill();
  }
  if (WiFi.status() == WL_CONNECTED && timeValid()) {
    if (calEnabled() && millis() >= nextCal) {
      bool ok = fetchCalendar();
      nextCal = millis() + (ok ? 900000UL : 60000UL);
      if (nextCal == 0) nextCal = 1;
      if (rebuildPill()) drawPill();
    }
    bool wantNews = cfgPill != 2 && cfgNews[0] && (!calEnabled() || (calFetched && rawN == 0));
    if (wantNews && millis() >= nextNews) {
      bool ok = fetchNews();
      nextNews = millis() + (ok ? 1800000UL : 120000UL);
      if (nextNews == 0) nextNews = 1;
      if (rebuildPill()) drawPill();
    }
  }
#endif

  tickPill();

  tm n = nowTime();
  if (n.tm_min != lastMinute) refreshTimeUI();

  static int lastGhostKey = -1;                   // Halloween: ghosts float across every GHOST_EVERY_MIN minutes after dark
  if (!isDay && !sleepMode && timeValid() && n.tm_hour >= 12 && n.tm_min % GHOST_EVERY_MIN == 0) {   // evening only: after sunset, stops at midnight when the date changes
    int key = n.tm_yday * 1440 + n.tm_hour * 60 + n.tm_min;
    if (key != lastGhostKey) {
      lastGhostKey = key;
      const char* hd = holidayFor(n);
      if (hd && !strcmp(hd, "Halloween")) runGhosts();
    }
  }

  static int lastTkKey = -1;                      // Thanksgiving: turkey and chef run on the hour, 8 AM to 9 PM
  if (!sleepMode && timeValid() && n.tm_min == 0 && n.tm_hour >= TK_FIRST_HOUR && n.tm_hour <= TK_LAST_HOUR) {
    int key = n.tm_yday * 1440 + n.tm_hour * 60 + n.tm_min;
    if (key != lastTkKey) {
      lastTkKey = key;
      const char* hd = holidayFor(n);
      if (hd && !strcmp(hd, "Thanksgiving")) runThanksgiving();
    }
  }

  static int lastXmasHour = -1;                   // Christmas Day: the snow show plays on the hour, every hour (not in sleep mode)
  if (!sleepMode && timeValid() && n.tm_mon == 11 && n.tm_mday == 25 && n.tm_min == 0) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastXmasHour) { lastXmasHour = key; runChristmas(); }
  }
  static uint32_t lastBlink = 0;                  // December lights: blink about three times a second; redraw when the lights or the snow switch on or off
  static int lastXmState = -1;
  if (mode == MODE_MAIN && !fwRunning && !xmRunning && timeValid()) {
    int st = (xmLightsDate() ? 1 : 0) | (xmSnowDate() ? 2 : 0);
    if (st != lastXmState) { bool first = (lastXmState == -1); lastXmState = st; if (!sleepMode && (st || !first)) redrawAll(); }
    else if (xmLightsOn() && millis() - lastBlink >= 350) { lastBlink = millis(); xmPhase++; xmLightsStrip(); }
  }

  static int lastNyDayHour = -1;                  // New Year's Day: the sunrise + year flip on the hour, from 1 AM (not in sleep mode)
  if (!sleepMode && timeValid() && n.tm_mon == 0 && n.tm_mday == 1 && n.tm_min == 0 && n.tm_hour >= 1) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastNyDayHour) { lastNyDayHour = key; runNewYearDay(); }
  }
  static int lastVetKey = -1;                     // Veterans Day (Nov 11): the ribbons show at 8 AM, noon, 4 PM and 8 PM (not in sleep mode)
  if (!sleepMode && timeValid() && n.tm_mon == 10 && n.tm_mday == 11 && n.tm_min == 0 && (n.tm_hour == 8 || n.tm_hour == 12 || n.tm_hour == 16 || n.tm_hour == 20)) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastVetKey) { lastVetKey = key; runVeterans(); }
  }
  static int lastEveKey = -1;                     // Christmas Eve (Dec 24): Santa's sleigh on the hour, after dark, until midnight (not in sleep mode)
  if (!sleepMode && !isDay && timeValid() && n.tm_mon == 11 && n.tm_mday == 24 && n.tm_min == 0 && n.tm_hour >= 12) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastEveKey) { lastEveKey = key; runChristmasEve(); }
  }
  static int lastValKey = -1;                     // Valentine's Day (Feb 14): rising hearts at 8 AM, noon, 4 PM and 8 PM (not in sleep mode)
  if (!sleepMode && timeValid() && n.tm_mon == 1 && n.tm_mday == 14 && n.tm_min == 0 && (n.tm_hour == 8 || n.tm_hour == 12 || n.tm_hour == 16 || n.tm_hour == 20)) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastValKey) { lastValKey = key; runValentine(); }
  }
  static int lastMlkKey = -1;                     // MLK Day (third Monday of January): the doves fly at 8 AM, noon, 4 PM and 8 PM (not in sleep mode)
  if (!sleepMode && timeValid() && n.tm_mon == 0 && n.tm_wday == 1 && n.tm_mday >= 15 && n.tm_mday <= 21 && n.tm_min == 0 && (n.tm_hour == 8 || n.tm_hour == 12 || n.tm_hour == 16 || n.tm_hour == 20)) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastMlkKey) { lastMlkKey = key; runMLK(); }
  }
  static int lastEasterKey = -1;                  // Easter Sunday: the sunrise and gold cross at 8 AM, noon, 4 PM and 8 PM (not in sleep mode)
  if (!sleepMode && timeValid() && n.tm_min == 0 && (n.tm_hour == 8 || n.tm_hour == 12 || n.tm_hour == 16 || n.tm_hour == 20) && n.tm_wday == 0 && n.tm_mon >= 2 && n.tm_mon <= 3) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastEasterKey) {
      lastEasterKey = key;
      const char* hd = holidayFor(n);
      if (hd && !strcmp(hd, "Easter")) runEaster();
    }
  }
  static int lastNyeKey = -1;                     // New Year's Eve: the midnight countdown starts at 11:59:42 PM (any mode, even sleep mode)
  if (timeValid() && n.tm_mon == 11 && n.tm_mday == 31 && n.tm_hour == 23 && n.tm_min == 59 && n.tm_sec >= 42 && n.tm_sec <= 56 && lastNyeKey != n.tm_yday) {
    lastNyeKey = n.tm_yday;
    runFireworks(true);
  }
  static int lastNyeHour = -1;                    // New Year's Eve: a small show on the hour, only in the night cycle
  if (!isDay && !sleepMode && timeValid() && n.tm_mon == 11 && n.tm_mday == 31 && n.tm_min == 0) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastNyeHour) { lastNyeHour = key; runFireworks(false); }
  }
  static int lastJulKey = -1;                     // 4th of July: the same countdown, but it ends at 10:00 PM (any mode), then no more animations
  if (timeValid() && n.tm_mon == 6 && n.tm_mday == 4 && n.tm_hour == 21 && n.tm_min == 59 && n.tm_sec >= 42 && n.tm_sec <= 56 && lastJulKey != n.tm_yday) {
    lastJulKey = n.tm_yday;
    runFireworks(true, true);
  }
  static int lastJulHour = -1;                    // 4th of July: the small show on the hour, night cycle only, and only BEFORE the 10 PM finale
  if (!isDay && !sleepMode && timeValid() && n.tm_mon == 6 && n.tm_mday == 4 && n.tm_min == 0 && n.tm_hour < 22) {
    int key = n.tm_yday * 24 + n.tm_hour;
    if (key != lastJulHour) { lastJulHour = key; runFireworks(false); }
  }

  uint32_t now = millis();
  for (int i = 0; i < 6; i++) {                   // each sports tile scrolls on its own timer
    if (cfgType[i] == TT_SPORTS && leagues[i].n > 1 && now - leagues[i].last >= (scoreRotateMs + (uint32_t)i * 1500)) {
      leagues[i].idx = (leagues[i].idx + 1) % leagues[i].n;
      leagues[i].last = now;
      drawSport(i);
    }
  }
}
