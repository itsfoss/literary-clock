#include <Arduino.h>
#include <string.h>
#include <WiFi.h>
#include "time.h"
#include "EPD.h"
#include "EPD_GUI.h"
#include "quotes_data.h"

// ===== Fill in your WiFi credentials here =====
const char* ssid     = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";

// ===== NTP / timezone (IST, no DST) =====
const char* ntpServer = "pool.ntp.org";
const long  gmtOffset_sec = 19800;
const int   daylightOffset_sec = 0;

uint8_t Image_BW[15000];

// ===== Layout budget =====
const int MARGIN = 6;
const int HEADER_H = 34;
const int FOOTER_H = 26;
const int CONTENT_TOP = HEADER_H;
const int CONTENT_W = EPD_W - 2 * MARGIN;
const int CONTENT_H = EPD_H - HEADER_H - FOOTER_H;

// Candidate body font sizes, largest first.
const int CANDIDATE_SIZES[] = {24, 16, 12};
const int NUM_CANDIDATES = 3;

const int MAX_TOKENS = 150;
const int MAX_LINES = 20;

struct Token {
  String text;
  bool isBold;
};

struct Line {
  int startTok;
  int endTok;  // exclusive
};

Token tokens[MAX_TOKENS];
int tokenCount = 0;
Line lines[MAX_LINES];
int lineCount = 0;

// ===== Text measurement / bold sizing =====

int textWidth(const String& s, int fontSize) {
  return s.length() * (fontSize / 2);
}

// The display font only supports fixed sizes {8,12,16,24,48}. Bold phrase
// steps up to the next valid size where one exists; at the top tier (24)
// there's no safe bigger option, so it stays the same size and relies on
// the underline (added unconditionally below) for emphasis instead.
int boldSizeFor(int bodySize) {
  if (bodySize == 12) return 16;
  if (bodySize == 16) return 24;
  return bodySize;
}

// ===== Tokenizing / word-wrap =====

void splitWords(const String& s, bool bold) {
  int start = 0;
  int n = s.length();
  while (start < n && tokenCount < MAX_TOKENS) {
    while (start < n && s[start] == ' ') start++;
    int end = s.indexOf(' ', start);
    if (end == -1) end = n;
    if (end > start) {
      tokens[tokenCount].text = s.substring(start, end);
      tokens[tokenCount].isBold = bold;
      tokenCount++;
    }
    start = end;
  }
}

void tokenize(const String& text, const String& boldPhrase) {
  tokenCount = 0;
  // Case-insensitive match: ~2% of quotes have the bold phrase capitalized
  // in the sentence (e.g. "Midnight is approaching...") while the CSV's
  // boldPhrase column is lowercase ("midnight") - a case-sensitive search
  // would silently fail to find and emphasize these.
  String textLower = text;
  textLower.toLowerCase();
  String boldLower = boldPhrase;
  boldLower.toLowerCase();
  int idx = textLower.indexOf(boldLower);
  if (idx < 0) {
    splitWords(text, false);
    return;
  }
  splitWords(text.substring(0, idx), false);
  if (tokenCount < MAX_TOKENS) {
    // Use the actual-cased substring from the original text (not the CSV's
    // lowercase version) so sentence capitalization is preserved on screen.
    tokens[tokenCount].text = text.substring(idx, idx + boldPhrase.length());
    tokens[tokenCount].isBold = true;
    tokenCount++;
  }
  splitWords(text.substring(idx + boldPhrase.length()), false);
}

bool wrapTokens(int bodySize, int boldSize, int maxWidth, int maxLines) {
  lineCount = 0;
  int spaceWidth = bodySize / 2;
  int i = 0;
  while (i < tokenCount) {
    if (lineCount >= maxLines) return false;
    int start = i;
    int lineW = 0;
    bool first = true;
    while (i < tokenCount) {
      int font = tokens[i].isBold ? boldSize : bodySize;
      int w = textWidth(tokens[i].text, font);
      int add = w + (first ? 0 : spaceWidth);
      if (!first && (lineW + add > maxWidth)) break;
      lineW += add;
      i++;
      first = false;
    }
    if (i == start) i = start + 1;
    lines[lineCount].startTok = start;
    lines[lineCount].endTok = i;
    lineCount++;
  }
  return true;
}

int pickSizeAndWrap() {
  for (int c = 0; c < NUM_CANDIDATES; c++) {
    int bodySize = CANDIDATE_SIZES[c];
    int boldSize = boldSizeFor(bodySize);
    int lineH = boldSize + 4;
    int maxLines = CONTENT_H / lineH;
    if (maxLines < 1) continue;
    if (wrapTokens(bodySize, boldSize, CONTENT_W, maxLines)) {
      return bodySize;
    }
  }
  int bodySize = CANDIDATE_SIZES[NUM_CANDIDATES - 1];
  int boldSize = boldSizeFor(bodySize);
  int lineH = boldSize + 4;
  int maxLines = CONTENT_H / lineH;
  wrapTokens(bodySize, boldSize, CONTENT_W, maxLines);
  return bodySize;
}

// ===== Drawing =====

void drawWrappedQuote(int bodySize) {
  int boldSize = boldSizeFor(bodySize);
  int lineH = boldSize + 4;
  int spaceWidth = bodySize / 2;
  int y = CONTENT_TOP;
  for (int l = 0; l < lineCount; l++) {
    int x = MARGIN;
    for (int t = lines[l].startTok; t < lines[l].endTok; t++) {
      if (tokens[t].isBold) {
        bool isBigger = boldSize > bodySize;
        int yDraw = isBigger ? (y - 4) : y;
        EPD_ShowString(x, yDraw, tokens[t].text.c_str(), boldSize, BLACK);
        int w = textWidth(tokens[t].text, boldSize);
        // Underline always applied to the time phrase, regardless of tier
        int lineY = yDraw + boldSize + 2;
        for (int px = x; px < x + w; px++) {
          Paint_SetPixel(px, lineY, BLACK);
          Paint_SetPixel(px, lineY + 1, BLACK);
        }
        x += w + spaceWidth;
      } else {
        EPD_ShowString(x, y, tokens[t].text.c_str(), bodySize, BLACK);
        x += textWidth(tokens[t].text, bodySize) + spaceWidth;
      }
    }
    y += lineH;
  }
}

void drawHeader(const char* dateStr) {
  EPD_ShowString(MARGIN, 4, dateStr, 24, BLACK);
  for (int x = MARGIN; x < EPD_W - MARGIN; x++) {
    Paint_SetPixel(x, HEADER_H - 4, BLACK);
    Paint_SetPixel(x, HEADER_H - 3, BLACK);
  }
}

void drawFooter(const String& book, const String& author) {
  String footer = "- " + book + ", " + author;
  int fontSize = 12;
  int w = textWidth(footer, fontSize);
  int x = EPD_W - MARGIN - w;
  if (x < MARGIN) x = MARGIN;
  int y = EPD_H - FOOTER_H + 6;
  EPD_ShowString(x, y, footer.c_str(), fontSize, BLACK);
}

void clear_all() {
  EPD_Clear();
  Paint_NewImage(Image_BW, EPD_W, EPD_H, 0, WHITE);
  EPD_Full(WHITE);
  EPD_Display_Part(0, 0, EPD_W, EPD_H, Image_BW);
}

// ===== Quote lookup =====

// Finds every quote matching the given "HH:MM" string. Returns how many were
// found (up to maxMatches), filling `matchIndices` with their positions in QUOTES.
int findQuoteIndices(const char* timeStr, int* matchIndices, int maxMatches) {
  int count = 0;
  for (int i = 0; i < QUOTES_COUNT && count < maxMatches; i++) {
    if (strcmp(QUOTES[i].time, timeStr) == 0) {
      matchIndices[count++] = i;
    }
  }
  return count;
}

// ===== Main render =====

void renderClockFace(struct tm& timeinfo, const char* nowTime) {
  int matches[40];
  int matchCount = findQuoteIndices(nowTime, matches, 40);
  int chosenIdx;
  if (matchCount > 0) {
    chosenIdx = matches[random(matchCount)];
  } else {
    // Falls back to a random quote if this exact minute has no match. This
    // will happen often with the 100-row sample CSV (which only covers a
    // handful of times) - once you regenerate quotes_data.h from the full
    // dataset covering all 1440 minutes, every minute should have a match
    // and this fallback shouldn't trigger in normal operation.
    Serial.println("[WARN] No quote found for this exact minute - using a random one instead.");
    chosenIdx = random(QUOTES_COUNT);
  }
  const Quote& q = QUOTES[chosenIdx];

  Serial.print("[STEP] ");
  Serial.print(nowTime);
  Serial.print(" -> quote index ");
  Serial.print(chosenIdx);
  Serial.print(" (");
  Serial.print(strlen(q.text));
  Serial.println(" chars)");

  char dateStr[24];
  strftime(dateStr, sizeof(dateStr), "%a, %b %d", &timeinfo);

  clear_all();

  tokenize(String(q.text), String(q.boldPhrase));
  int chosenSize = pickSizeAndWrap();
  Serial.print("[STEP] Font size: ");
  Serial.print(chosenSize);
  Serial.print("px, ");
  Serial.print(lineCount);
  Serial.println(" lines");

  drawHeader(dateStr);
  drawWrappedQuote(chosenSize);
  drawFooter(String(q.book), String(q.author));

  EPD_Display_Part(0, 0, EPD_W, EPD_H, Image_BW);
  EPD_Sleep();
  Serial.println("[STEP] Refresh done");
}

// ===== WiFi / NTP =====

bool connectWiFiAndSyncTime() {
  Serial.println("[STEP] Connecting to WiFi...");
  WiFi.begin(ssid, password);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    if (millis() - start > 20000) {
      Serial.println();
      Serial.println("[ERROR] WiFi connect timed out after 20s. Check ssid/password, and that this is a 2.4GHz network.");
      return false;
    }
  }
  Serial.println();
  Serial.print("[STEP] WiFi connected, IP: ");
  Serial.println(WiFi.localIP());

  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  struct tm timeinfo;
  int attempts = 0;
  while (!getLocalTime(&timeinfo) && attempts < 10) {
    Serial.println("[NTP] Waiting for time sync...");
    delay(1000);
    attempts++;
  }
  if (attempts >= 10) {
    Serial.println("[ERROR] NTP sync failed after 10s.");
    return false;
  }
  Serial.println("[STEP] Time synced.");
  return true;
}

char lastRenderedTime[6] = "";  // empty so the very first loop() always triggers a render

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println();
  Serial.println("[STEP] Literary clock starting");

  randomSeed(analogRead(0));  // seed the random picker (analog pin floats a bit, good enough here)

  pinMode(7, OUTPUT);
  digitalWrite(7, HIGH);
  EPD_GPIOInit();

  while (!connectWiFiAndSyncTime()) {
    Serial.println("[STEP] Retrying WiFi/NTP in 5s...");
    delay(5000);
  }
}

void loop() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    Serial.println("[WARN] Could not read local time, retrying...");
    delay(2000);
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WARN] WiFi dropped - reconnecting...");
    WiFi.reconnect();
  }

  char nowTime[6];
  strftime(nowTime, sizeof(nowTime), "%H:%M", &timeinfo);

  if (strcmp(nowTime, lastRenderedTime) != 0) {
    strcpy(lastRenderedTime, nowTime);
    renderClockFace(timeinfo, nowTime);
  }

  delay(1000);  // check once a second; actual refresh only happens when the minute changes
}
