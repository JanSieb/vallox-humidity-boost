/*
 * Vallox BOOST
 *
 * ESP32-C3
 *
 * Aktueller Stand:
 *   - WLAN Setup über eigenen AP
 *   - WLAN-Konfiguration persistent
 *   - AP -> Heim-WLAN Übergang
 *   - feste mDNS-Adresse: vallox-boost.local
 *   - Weboberfläche
 *   - Vallox-IP persistent speichern
 *   - Vallox im lokalen Netz suchen
 *   - manuelle Vallox-IP als Fallback
 *
 * Vallox-BOOST-Steuerung über WebSocket
 * - BOOST für 30 Minuten
 * - vorheriges Vallox-Profil merken
 * - nach BOOST vorheriges Profil wiederherstellen
 */

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <miniz.h>
#include <ArduinoWebsockets.h>
#include <math.h>
#include <time.h>
#include "esp_system.h"
using namespace websockets;


// ============================================================
// Konfiguration
// ============================================================

const char* AP_PREFIX = "Vallox-Setup-";
const char* AP_PASSWORD = "vallox123";
const unsigned long BOOT_COUNTER_RESET_MS = 10000;
const unsigned long SETUP_AP_TIMEOUT_MS = 180000;
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 30000;
const int SETUP_BOOT_THRESHOLD = 3;

const byte DNS_PORT = 53;

const char* MDNS_HOSTNAME = "vallox-boost";

const unsigned long WIFI_TIMEOUT_MS = 15000;

const char* NTP_SERVER_1 = "pool.ntp.org";
const char* NTP_SERVER_2 = "time.nist.gov";
const char* LOCAL_TIMEZONE = "CET-1CEST,M3.5.0,M10.5.0/3";
const int SYSTEM_TIME_MIN_VALID_YEAR = 2025;

const int DAILY_REBOOT_HOUR = 0;
const int DAILY_REBOOT_MINUTE = 5;


WebServer server(80);
DNSServer dnsServer;
Preferences preferences;

bool setupMode = false;
bool setupApTimedOut = false;
bool bootCounterReset = false;
bool networkServicesStarted = false;
bool restartInfoRecorded = false;
int bootSequenceCount = 0;
unsigned long bootStartedAt = 0;
unsigned long setupApStartedAt = 0;
unsigned long lastWiFiReconnectAttempt = 0;

bool valloxScanActive = false;
int valloxScanCurrent = 1;
int valloxScanStart = 1;
int valloxScanEnd = 255;

IPAddress valloxScanFoundIP;
String valloxScanStatus = "";

struct HumiditySample {
    unsigned long timestamp;
    float humidity;
};

struct BoostConfig {
    float onThreshold;
    float offThreshold;
    unsigned long intervalSeconds;
    unsigned long historyMinutes;
};

const float DEFAULT_BOOST_ON_THRESHOLD = 5.0;
const float DEFAULT_BOOST_OFF_THRESHOLD = 1.0;
const unsigned long DEFAULT_INTERVAL_SECONDS = 60;
const unsigned long DEFAULT_HISTORY_MINUTES = 15;

// Mindestanzahl erfolgreicher Messwerte für eine gültige Vergleichshistorie.
// Zusätzlich muss der konfigurierte Vergleichszeitraum zeitlich abgedeckt sein.
const int MINIMUM_HUMIDITY_SAMPLES = 5;

const int HUMIDITY_HISTORY_MAX_SAMPLES = 400;

BoostConfig boostConfig;

Preferences boostPreferences;

HumiditySample humidityHistory[HUMIDITY_HISTORY_MAX_SAMPLES];
int humidityHistoryCount = 0;

// 24-Stunden-Verlauf: ein aggregierter Datenpunkt pro Minute.
const int GRAPH_HISTORY_MAX_POINTS = 24 * 60;
const int GRAPH_BUCKET_COUNT = 3;
const int GRAPH_RH_DEFAULT_MIN = 40;
const int GRAPH_RH_DEFAULT_MAX = 60;
const int GRAPH_X_AXIS_LABEL_INTERVAL_HOURS = 3;

struct GraphPoint {
    uint32_t timestamp;
    float humidity;
    float fanSpeed;
};

struct GraphBucket {
    uint32_t minuteKey;
    float humiditySum;
    float fanSpeedSum;
    uint16_t sampleCount;
    bool active;
};

GraphPoint graphHistory[GRAPH_HISTORY_MAX_POINTS];
int graphHistoryStart = 0;
int graphHistoryCount = 0;

GraphBucket graphBuckets[GRAPH_BUCKET_COUNT] = {};

float currentFanSpeed = NAN;

enum BoostState {
    BOOST_NORMAL,
    BOOST_ACTIVE,
    BOOST_RECOVERY
};

BoostState boostState = BOOST_NORMAL;

float boostReferenceHumidity = NAN;

// Sperrt nach manuellem Abbruch den Neustart bis zur ursprünglichen Ausschaltschwelle.
bool boostRestartLocked = false;

unsigned long recoveryStartedAt = 0;

enum ValloxProfile {
    VALLOX_PROFILE_UNKNOWN = -1,
    VALLOX_PROFILE_HOME = 0,
    VALLOX_PROFILE_AWAY = 1,
    VALLOX_PROFILE_BOOST = 2,
    VALLOX_PROFILE_FIREPLACE = 3,
    VALLOX_PROFILE_EXTRA = 4,
    VALLOX_PROFILE_AUTO = 5
};

ValloxProfile currentValloxProfile =
    VALLOX_PROFILE_UNKNOWN;

ValloxProfile previousValloxProfile =
    VALLOX_PROFILE_UNKNOWN;

unsigned int previousValloxProfileTimer = 0;

//WebsocketsClient valloxWebsocket;

bool valloxHumidityResponseReceived = false;

float currentHumidity = NAN;

unsigned long lastHumidityMeasurement = 0;

bool systemTimeValid = false;

esp_reset_reason_t bootResetReason = ESP_RST_UNKNOWN;
bool bootWasPlanned = false;
uint64_t bootPlannedEpoch = 0;
uint64_t lastRestartEpoch = 0;
String lastRestartReason = "";

String resetReasonName(esp_reset_reason_t reason)
{
    switch (reason) {
        case ESP_RST_POWERON:
            return "Power-On";
        case ESP_RST_EXT:
            return "externer Reset";
        case ESP_RST_SW:
            return "Software-Reset";
        case ESP_RST_PANIC:
            return "Panic/Crash";
        case ESP_RST_INT_WDT:
            return "Interrupt-Watchdog";
        case ESP_RST_TASK_WDT:
            return "Task-Watchdog";
        case ESP_RST_WDT:
            return "Watchdog";
        case ESP_RST_DEEPSLEEP:
            return "Deep-Sleep";
        case ESP_RST_BROWNOUT:
            return "Brownout";
        case ESP_RST_SDIO:
            return "SDIO-Reset";
        case ESP_RST_USB:
            return "USB-Reset";
        case ESP_RST_JTAG:
            return "JTAG-Reset";
        case ESP_RST_EFUSE:
            return "eFuse-Fehler";
        case ESP_RST_PWR_GLITCH:
            return "Power-Glitch";
        case ESP_RST_CPU_LOCKUP:
            return "CPU-Lockup";
        default:
            return "unbekannt";
    }
}


bool getSystemTime(struct tm& timeinfo)
{
    if (!getLocalTime(&timeinfo, 0)) {
        return false;
    }

    return (timeinfo.tm_year + 1900) >= SYSTEM_TIME_MIN_VALID_YEAR;
}


String getSystemTimeString()
{
    struct tm timeinfo;

    if (!getSystemTime(timeinfo)) {
        return "--:-- --.--.----";
    }

    char buffer[32];

    strftime(
        buffer,
        sizeof(buffer),
        "%H:%M %d.%m.%Y",
        &timeinfo
    );

    return String(buffer);
}


String formatRestartTimestamp(uint64_t epoch, bool withSeconds)
{
    if (epoch == 0) {
        return "--:-- --.--.----";
    }

    time_t timestamp = (time_t)epoch;
    struct tm timeinfo;

    if (!localtime_r(&timestamp, &timeinfo)) {
        return "--:-- --.--.----";
    }

    char buffer[32];

    if (withSeconds) {
        strftime(
            buffer,
            sizeof(buffer),
            "%H:%M:%S am %d.%m.%Y",
            &timeinfo
        );
    } else {
        strftime(
            buffer,
            sizeof(buffer),
            "%H:%M am %d.%m.%Y",
            &timeinfo
        );
    }

    return String(buffer);
}


bool getCurrentSystemEpoch(uint64_t& epoch)
{
    struct tm timeinfo;

    if (!getSystemTime(timeinfo)) {
        return false;
    }

    time_t timestamp = mktime(&timeinfo);

    if (timestamp <= 0) {
        return false;
    }

    epoch = (uint64_t)timestamp;
    return true;
}


// Originale Volkszähler-Minutenwerte vom 04.12.2026 (00:00 bis 11:21).
// RH: Minutenmittelwert, in Zehntelprozent als Offset zu 48,0 %.
// Lüfter: letzter bekannter Minutenwert; 255 bedeutet vor der ersten Messung "kein Wert".
const bool GRAPH_DUMMY_DATA_ENABLED = false;
const uint16_t GRAPH_DUMMY_START_MINUTE = 0;

struct GraphDummyMinute {
    int8_t humidityOffset;
    uint8_t fanSpeed;
};

const GraphDummyMinute GRAPH_DUMMY_DATA[] = {
{10,255}, {10,255}, {10,255}, {10,20}, {10,20}, {10,20}, {15,20}, {20,20}, {10,20}, {20,20}, {20,20}, {20,20},
{20,20}, {15,20}, {15,20}, {10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {10,20},
{15,20}, {20,20}, {10,20}, {15,20}, {15,20}, {15,20}, {15,20}, {20,20}, {15,20}, {10,20}, {10,20}, {10,20},
{10,20}, {10,20}, {20,20}, {10,20}, {20,20}, {15,20}, {15,20}, {10,20}, {20,20}, {10,20}, {20,20}, {20,20},
{10,20}, {20,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {20,20}, {20,20}, {20,20}, {15,20}, {10,20},
{10,20}, {10,20}, {20,20}, {10,20}, {20,20}, {10,20}, {20,20}, {20,20}, {10,20}, {10,20}, {20,20}, {20,20},
{10,20}, {10,20}, {15,20}, {20,20}, {10,20}, {20,20}, {10,20}, {20,20}, {15,20}, {10,20}, {10,20}, {20,20},
{10,20}, {10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {10,20}, {10,20}, {20,20},
{10,20}, {10,20}, {10,20}, {20,20}, {10,20}, {20,20}, {10,20}, {20,20}, {10,20}, {15,20}, {15,20}, {20,20},
{15,20}, {10,20}, {10,20}, {20,20}, {20,20}, {10,20}, {10,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20},
{15,20}, {15,20}, {15,20}, {10,20}, {15,20}, {20,20}, {20,20}, {10,20}, {10,20}, {15,20}, {20,20}, {20,20},
{10,20}, {20,20}, {20,20}, {10,20}, {20,20}, {20,20}, {10,20}, {10,20}, {10,20}, {20,20}, {15,20}, {15,20},
{15,20}, {10,20}, {15,20}, {15,20}, {20,20}, {10,20}, {15,20}, {15,20}, {15,20}, {20,20}, {20,20}, {20,20},
{10,20}, {20,20}, {20,20}, {10,20}, {10,20}, {20,20}, {10,20}, {20,20}, {20,20}, {10,20}, {20,20}, {15,20},
{10,20}, {10,20}, {20,20}, {10,20}, {20,20}, {20,20}, {10,20}, {20,20}, {10,20}, {20,20}, {10,20}, {15,20},
{20,20}, {15,20}, {15,20}, {15,20}, {15,20}, {10,20}, {15,20}, {20,20}, {15,20}, {15,20}, {10,20}, {20,20},
{10,20}, {10,20}, {20,20}, {15,20}, {15,20}, {10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {20,20}, {10,20},
{10,20}, {10,20}, {15,20}, {15,20}, {20,20}, {10,20}, {10,20}, {10,20}, {15,20}, {15,20}, {20,20}, {15,20},
{10,20}, {20,20}, {15,20}, {10,20}, {20,20}, {10,20}, {20,20}, {10,20}, {10,20}, {15,20}, {15,20}, {15,20},
{15,20}, {20,20}, {15,20}, {10,20}, {15,20}, {20,20}, {15,20}, {10,20}, {20,20}, {20,20}, {20,20}, {20,20},
{20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20},
{20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {20,20}, {10,20}, {20,20}, {20,20}, {10,20}, {20,20},
{20,20}, {20,20}, {20,20}, {10,20}, {20,20}, {20,20}, {15,20}, {15,20}, {15,20}, {15,20}, {10,20}, {10,20},
{20,20}, {20,20}, {20,20}, {20,20}, {10,20}, {20,20}, {15,20}, {15,20}, {15,20}, {15,20}, {10,20}, {20,20},
{15,20}, {15,20}, {15,20}, {10,20}, {20,20}, {10,20}, {20,20}, {10,20}, {10,20}, {10,20}, {10,20}, {20,20},
{10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {10,20}, {20,20}, {20,20}, {10,20}, {20,20}, {20,20}, {15,20},
{15,20}, {10,20}, {15,20}, {15,20}, {20,20}, {20,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20},
{20,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {20,20}, {20,20}, {20,20}, {15,20}, {15,20}, {15,20},
{15,20}, {15,20}, {15,20}, {10,20}, {20,20}, {10,20}, {10,20}, {10,20}, {15,20}, {20,20}, {10,20}, {10,20},
{10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {20,20}, {20,20}, {20,20}, {10,20},
{10,20}, {10,20}, {10,20}, {10,20}, {20,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20},
{10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {10,20}, {0,20},
{10,20}, {10,20}, {10,20}, {5,20}, {5,20}, {5,20}, {5,20}, {0,20}, {5,20}, {10,20}, {10,20}, {10,20},
{10,20}, {10,20}, {5,20}, {5,20}, {5,20}, {5,20}, {5,20}, {0,20}, {10,20}, {10,20}, {10,20}, {10,20},
{5,20}, {0,20}, {5,20}, {10,20}, {10,20}, {10,20}, {10,20}, {0,20}, {0,20}, {0,20}, {5,20}, {5,20},
{5,50}, {5,50}, {5,50}, {5,50}, {0,50}, {0,50}, {10,50}, {0,50}, {0,50}, {5,50}, {5,50}, {5,50},
{10,50}, {10,50}, {5,50}, {20,50}, {20,50}, {10,50}, {10,50}, {10,50}, {0,50}, {0,50}, {0,50}, {0,50},
{0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {5,50}, {5,50}, {0,50}, {5,50}, {5,50},
{5,50}, {10,50}, {5,50}, {0,50}, {0,50}, {0,50}, {5,50}, {5,50}, {5,50}, {5,50}, {5,50}, {5,50},
{10,50}, {5,50}, {0,50}, {5,50}, {5,50}, {10,50}, {10,50}, {5,50}, {5,50}, {5,50}, {5,50}, {5,50},
{5,50}, {35,50}, {50,50}, {65,50}, {65,85}, {75,93}, {75,93}, {60,93}, {35,93}, {40,93}, {40,93}, {40,85},
{40,85}, {30,85}, {30,85}, {20,85}, {30,85}, {20,50}, {20,50}, {30,50}, {30,50}, {30,50}, {20,50}, {25,50},
{30,50}, {20,50}, {30,50}, {25,50}, {20,50}, {30,50}, {25,50}, {20,50}, {25,50}, {25,50}, {25,50}, {25,50},
{30,50}, {20,50}, {30,50}, {20,50}, {20,50}, {25,50}, {25,50}, {25,50}, {25,50}, {25,50}, {25,50}, {25,50},
{25,50}, {25,50}, {25,50}, {20,50}, {20,50}, {20,50}, {20,50}, {20,50}, {10,50}, {15,50}, {20,50}, {15,50},
{15,50}, {15,50}, {10,50}, {20,50}, {10,50}, {10,50}, {10,50}, {20,50}, {10,50}, {15,50}, {15,50}, {15,50},
{15,50}, {15,50}, {15,50}, {15,50}, {20,50}, {10,50}, {10,50}, {20,50}, {10,50}, {20,50}, {10,50}, {10,50},
{10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50},
{10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {10,50}, {5,50}, {5,50}, {5,50}, {5,50}, {5,50},
{5,50}, {5,50}, {5,50}, {5,50}, {0,50}, {10,50}, {10,50}, {10,50}, {0,50}, {10,50}, {10,50}, {10,50},
{10,50}, {5,85}, {0,85}, {0,85}, {0,85}, {10,85}, {0,85}, {0,85}, {10,85}, {0,85}, {0,85}, {10,85},
{0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85}, {0,85},
{0,85}, {-10,85}, {0,85}, {0,85}, {-5,85}, {-5,85}, {-5,50}, {-5,50}, {-5,50}, {-5,50}, {-5,50}, {-5,50},
{-5,50}, {-10,50}, {0,50}, {0,50}, {0,50}, {0,50}, {-10,50}, {-10,50}, {0,50}, {-10,50}, {-5,50}, {0,50},
{0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {0,50}, {-10,50}, {0,50}, {0,50}, {0,50},
{-10,50}, {-5,50}, {0,50}, {0,50}, {0,50}, {-10,50}, {0,50}, {-10,50}, {-10,50}, {-10,50}, {-5,50}, {-5,50},
{0,50}, {-10,50}, {0,50}, {-5,50}, {-10,50}, {-10,50}, {-10,50}, {-10,50}, {-10,50}, {-5,50}
};

const size_t GRAPH_DUMMY_SAMPLE_COUNT =
    sizeof(GRAPH_DUMMY_DATA) / sizeof(GRAPH_DUMMY_DATA[0]);


void populateGraphDummyData()
{
    if (!GRAPH_DUMMY_DATA_ENABLED || graphHistoryCount > 0) {
        return;
    }

    uint64_t nowEpoch = 0;
    struct tm today;

    if (!getCurrentSystemEpoch(nowEpoch) ||
        !getSystemTime(today)) {
        Serial.println("Dummy-Graphdaten: keine gültige Systemzeit.");
        return;
    }

    // Diese Testreihe gehört ausschließlich zum 04.12.2026.
    if (today.tm_year + 1900 != 2026 ||
        today.tm_mon != 11 ||
        today.tm_mday != 4) {
        Serial.println("Dummy-Graphdaten: Datum passt nicht zum Datensatz.");
        return;
    }

    today.tm_hour = 0;
    today.tm_min = 0;
    today.tm_sec = 0;

    const time_t midnight = mktime(&today);
    size_t inserted = 0;

    for (size_t i = 0; i < GRAPH_DUMMY_SAMPLE_COUNT; i++) {
        const uint32_t timestamp =
            (uint32_t)midnight +
            (GRAPH_DUMMY_START_MINUTE + i) * 60UL;

        // Keine Werte aus der Zukunft übernehmen.
        if ((uint64_t)timestamp > nowEpoch) {
            break;
        }

        const GraphDummyMinute& sample = GRAPH_DUMMY_DATA[i];

        const float humidity =
            48.0f + sample.humidityOffset / 10.0f;

        const float fanSpeed =
            sample.fanSpeed == 255 ? NAN : (float)sample.fanSpeed;

        addGraphPoint(
            timestamp,
            humidity,
            fanSpeed
        );

        inserted++;
    }

    Serial.print("Graph-Visualisierungstest: ");
    Serial.print(inserted);
    Serial.println(" echte Volkszähler-Minutenwerte eingefügt.");
}


void cleanupGraphHistory(uint32_t now)
{
    while (graphHistoryCount > 0) {

        const GraphPoint& oldest =
            graphHistory[graphHistoryStart];

        if (now - oldest.timestamp < 86400UL) {
            break;
        }

        graphHistoryStart =
            (graphHistoryStart + 1) % GRAPH_HISTORY_MAX_POINTS;

        graphHistoryCount--;
    }
}


void addGraphPoint(
    uint32_t timestamp,
    float humidity,
    float fanSpeed
)
{
    int index;

    if (graphHistoryCount < GRAPH_HISTORY_MAX_POINTS) {

        index =
            (graphHistoryStart + graphHistoryCount) %
            GRAPH_HISTORY_MAX_POINTS;

        graphHistoryCount++;

    } else {

        index = graphHistoryStart;

        graphHistoryStart =
            (graphHistoryStart + 1) %
            GRAPH_HISTORY_MAX_POINTS;
    }

    graphHistory[index].timestamp = timestamp;
    graphHistory[index].humidity = humidity;
    graphHistory[index].fanSpeed = fanSpeed;
}


void processGraphHistory()
{
    uint64_t epoch = 0;

    if (!getCurrentSystemEpoch(epoch)) {
        return;
    }

    uint32_t now = (uint32_t)epoch;

    for (int i = 0; i < GRAPH_BUCKET_COUNT; i++) {

        GraphBucket& bucket = graphBuckets[i];

        if (!bucket.active) {
            continue;
        }

        // Zeitfenster laufen von xx:xx:30 bis xx:xx:30.
        // Erst 30 Sekunden nach Fensterende wird aggregiert.
        uint64_t windowEnd =
            (uint64_t)bucket.minuteKey * 60ULL + 30ULL;

        if ((uint64_t)now < windowEnd) {
            continue;
        }

        if (bucket.sampleCount > 0) {

            float averageHumidity =
                bucket.humiditySum / bucket.sampleCount;

            float averageFanSpeed =
                bucket.fanSpeedSum / bucket.sampleCount;

            addGraphPoint(
                bucket.minuteKey * 60UL,
                averageHumidity,
                averageFanSpeed
            );
        }

        bucket.active = false;
        bucket.sampleCount = 0;
        bucket.humiditySum = 0.0;
        bucket.fanSpeedSum = 0.0;
    }

    cleanupGraphHistory(now);
}


void recordGraphSample(float humidity, float fanSpeed)
{
    if (isnan(humidity) || isnan(fanSpeed)) {
        return;
    }

    uint64_t epoch = 0;

    if (!getCurrentSystemEpoch(epoch)) {
        return;
    }

    processGraphHistory();

    uint32_t now = (uint32_t)epoch;

    // Die Fenstergrenzen liegen jeweils bei Sekunde :30.
    // Beispiel: 12:04:30 bis 12:05:30.
    uint32_t minuteKey = (now + 30UL) / 60UL;

    GraphBucket* target = nullptr;

    for (int i = 0; i < GRAPH_BUCKET_COUNT; i++) {

        if (graphBuckets[i].active &&
            graphBuckets[i].minuteKey == minuteKey) {

            target = &graphBuckets[i];
            break;
        }
    }

    if (target == nullptr) {

        for (int i = 0; i < GRAPH_BUCKET_COUNT; i++) {

            if (!graphBuckets[i].active) {
                target = &graphBuckets[i];
                break;
            }
        }
    }

    if (target == nullptr) {
        Serial.println("Graph-Puffer: kein freies Minutenfenster.");
        return;
    }

    if (!target->active) {

        target->minuteKey = minuteKey;
        target->humiditySum = 0.0;
        target->fanSpeedSum = 0.0;
        target->sampleCount = 0;
        target->active = true;
    }

    target->humiditySum += humidity;
    target->fanSpeedSum += fanSpeed;
    target->sampleCount++;
}


String getNextPlannedRestartString()
{
    struct tm timeinfo;

    if (!getSystemTime(timeinfo)) {
        return "--:-- --.--.----";
    }

    time_t now = mktime(&timeinfo);

    struct tm nextTime = timeinfo;

    if (timeinfo.tm_hour > DAILY_REBOOT_HOUR ||
        (timeinfo.tm_hour == DAILY_REBOOT_HOUR &&
         timeinfo.tm_min >= DAILY_REBOOT_MINUTE)) {

        nextTime.tm_mday++;
    }

    nextTime.tm_hour = DAILY_REBOOT_HOUR;
    nextTime.tm_min = DAILY_REBOOT_MINUTE;
    nextTime.tm_sec = 0;

    time_t nextTimestamp = mktime(&nextTime);

    if (nextTimestamp <= now) {
        return "--:-- --.--.----";
    }

    return formatRestartTimestamp(
        (uint64_t)nextTimestamp,
        false
    );
}


void loadRestartInfo()
{
    Preferences restartPreferences;

    restartPreferences.begin("restart", true);

    bootWasPlanned =
        restartPreferences.getBool("planned", false);

    bootPlannedEpoch =
        restartPreferences.getULong64("planEpoch", 0);

    lastRestartEpoch =
        restartPreferences.getULong64("lastEpoch", 0);

    lastRestartReason =
        restartPreferences.getString("lastReason", "");

    restartPreferences.end();
}


void recordCurrentRestart()
{
    uint64_t currentEpoch = 0;

    if (!getCurrentSystemEpoch(currentEpoch)) {
        Serial.println(
            "Restart-Information kann wegen ungültiger Systemzeit nicht gespeichert werden."
        );
        return;
    }

    if (bootWasPlanned && bootPlannedEpoch != 0) {
        lastRestartEpoch = bootPlannedEpoch;
        lastRestartReason = "geplant";
    } else {
        lastRestartEpoch = currentEpoch;
        lastRestartReason = resetReasonName(bootResetReason);
    }

    Preferences restartPreferences;

    restartPreferences.begin("restart", false);

    restartPreferences.putULong64(
        "lastEpoch",
        lastRestartEpoch
    );

    restartPreferences.putString(
        "lastReason",
        lastRestartReason
    );

    restartPreferences.putBool(
        "planned",
        false
    );

    restartPreferences.putULong64(
        "planEpoch",
        0
    );

    restartPreferences.end();

    Serial.print("Letzter Restart: ");
    Serial.print(formatRestartTimestamp(lastRestartEpoch, true));
    Serial.print(" (");
    Serial.print(lastRestartReason);
    Serial.println(")");
}


void markPlannedRestart()
{
    uint64_t plannedEpoch = 0;

    if (!getCurrentSystemEpoch(plannedEpoch)) {
        Serial.println(
            "Geplanter Neustart konnte nicht mit einer gültigen Systemzeit markiert werden."
        );
        return;
    }

    Preferences restartPreferences;

    restartPreferences.begin("restart", false);

    restartPreferences.putBool(
        "planned",
        true
    );

    restartPreferences.putULong64(
        "planEpoch",
        plannedEpoch
    );

    restartPreferences.end();
}


void startSystemTime()
{
    Serial.println();
    Serial.println("Synchronisiere Systemzeit über NTP ...");

    configTzTime(
        LOCAL_TIMEZONE,
        NTP_SERVER_1,
        NTP_SERVER_2
    );

    systemTimeValid = false;

    Serial.println("NTP-Zeitsynchronisation läuft im Hintergrund.");
}


void checkDailyReboot()
{
    struct tm timeinfo;

    if (!getSystemTime(timeinfo)) {
        systemTimeValid = false;
        return;
    }

    systemTimeValid = true;

    if (!restartInfoRecorded) {
        recordCurrentRestart();
        restartInfoRecorded = true;
    }

    if (timeinfo.tm_hour != DAILY_REBOOT_HOUR ||
        timeinfo.tm_min != DAILY_REBOOT_MINUTE) {

        return;
    }

    int dateKey =
        (timeinfo.tm_year + 1900) * 10000 +
        (timeinfo.tm_mon + 1) * 100 +
        timeinfo.tm_mday;

    Preferences rebootPreferences;

    rebootPreferences.begin("system", false);

    int lastRebootDate =
        rebootPreferences.getInt("rebootDate", 0);

    if (lastRebootDate == dateKey) {

        rebootPreferences.end();

        return;
    }

    rebootPreferences.putInt(
        "rebootDate",
        dateKey
    );

    rebootPreferences.end();

    Serial.println();
    Serial.println("========================================");
    Serial.println("Täglicher automatischer Neustart");
    Serial.print("Systemzeit: ");
    Serial.println(getSystemTimeString());
    Serial.println("ESP wird neu gestartet ...");
    Serial.println("========================================");

    markPlannedRestart();

    delay(1000);

    ESP.restart();
}




// ============================================================
// Hilfsfunktionen
// ============================================================

void cleanupHumidityHistory()
{
    unsigned long now = millis();

    int writeIndex = 0;

    for (int i = 0; i < humidityHistoryCount; i++) {

        // Ein zusätzliches Messintervall hält den Randwert fest,
        // bis die Historie den gesamten Vergleichszeitraum abdeckt.
        unsigned long historyAgeMs =
            (boostConfig.historyMinutes * 60UL +
             boostConfig.intervalSeconds) * 1000UL;

        if (now - humidityHistory[i].timestamp
            <= historyAgeMs) {

            humidityHistory[writeIndex] = humidityHistory[i];
            writeIndex++;
        }
    }

    humidityHistoryCount = writeIndex;
}

void addHumiditySample(float humidity)
{
    cleanupHumidityHistory();

    int maxSamples = min(
        HUMIDITY_HISTORY_MAX_SAMPLES,
        getRequiredHistorySamples()
    );

    if (humidityHistoryCount >= maxSamples) {

        for (int i = 1; i < humidityHistoryCount; i++) {
            humidityHistory[i - 1] = humidityHistory[i];
        }

        humidityHistoryCount--;
    }

    humidityHistory[humidityHistoryCount].timestamp = millis();
    humidityHistory[humidityHistoryCount].humidity = humidity;

    humidityHistoryCount++;
}

float getHumidityAverage()
{
    cleanupHumidityHistory();

    if (humidityHistoryCount == 0) {
        return NAN;
    }

    float sum = 0.0;

    for (int i = 0; i < humidityHistoryCount; i++) {
        sum += humidityHistory[i].humidity;
    }

    return sum / humidityHistoryCount;
}

const char* valloxProfileName(ValloxProfile profile)
{
    switch (profile) {
        case VALLOX_PROFILE_HOME:
            return "HOME";
        case VALLOX_PROFILE_AWAY:
            return "AWAY";
        case VALLOX_PROFILE_BOOST:
            return "BOOST";
        case VALLOX_PROFILE_FIREPLACE:
            return "FIREPLACE";
        case VALLOX_PROFILE_EXTRA:
            return "EXTRA";
        case VALLOX_PROFILE_AUTO:
            return "AUTO";
        default:
            return "UNBEKANNT";
    }
}


const char* boostStateName(BoostState state)
{
    switch (state) {
        case BOOST_NORMAL:
            return "NORMAL";
        case BOOST_ACTIVE:
            return "BOOST";
        case BOOST_RECOVERY:
            return "RECOVERY";
        default:
            return "UNBEKANNT";
    }
}


float getHistoryDurationMinutes()
{
    cleanupHumidityHistory();

    if (humidityHistoryCount < 2) {
        return 0.0;
    }

    unsigned long historyDurationMs =
        humidityHistory[humidityHistoryCount - 1].timestamp -
        humidityHistory[0].timestamp;

    return historyDurationMs / 60000.0;
}


bool isHumidityHistoryReady()
{
    cleanupHumidityHistory();

    if (humidityHistoryCount < MINIMUM_HUMIDITY_SAMPLES) {
        return false;
    }

    unsigned long historyDurationMs =
        humidityHistory[humidityHistoryCount - 1].timestamp -
        humidityHistory[0].timestamp;

    unsigned long requiredHistoryMs =
        boostConfig.historyMinutes * 60UL * 1000UL;

    return historyDurationMs >= requiredHistoryMs;
}


bool isRecoveryHistoryRebuilt()
{
    cleanupHumidityHistory();

    // Die Recovery ist erst beendet, wenn wir tatsächlich
    // wieder eine vollständige Vergleichshistorie haben.
    // Es reicht NICHT, dass nur ein neuer Messwert vorhanden ist.
    if (humidityHistoryCount < MINIMUM_HUMIDITY_SAMPLES ||
        humidityHistoryCount < 2) {
        return false;
    }

    unsigned long historyDurationMs =
        humidityHistory[humidityHistoryCount - 1].timestamp -
        humidityHistory[0].timestamp;

    unsigned long requiredHistoryMs =
        boostConfig.historyMinutes * 60UL * 1000UL;

    // Beide Bedingungen müssen erfüllt sein:
    //
    // 1. Die Historie deckt wieder den konfigurierten
    //    Vergleichszeitraum ab.
    //
    // 2. Der älteste noch vorhandene Messwert stammt
    //    bereits aus der Recovery-Zeit.
    //
    // Damit kann eine längere Kommunikationsstörung
    // die Recovery nicht vorzeitig beenden.
    return
        historyDurationMs >= requiredHistoryMs &&
        humidityHistory[0].timestamp >= recoveryStartedAt;
}


void onValloxHumidityMessage(WebsocketsMessage message)
{
    if (!message.isBinary()) {
        return;
    }

    // A_CYC_RH_VALUE:
    // Adresse 4363
    // Hardware-State-Bereich beginnt bei 4352
    // Vorherige Bereiche: 36 + 27 Werte
    // Index im Read-Table: 63 + (4363 - 4352) = 74
    // Jeder Wert ist 2 Byte, Big Endian.
    const int RH_BYTE_OFFSET = 74 * 2;

    if (message.length() < RH_BYTE_OFFSET + 2) {
        Serial.println("Vallox-Antwort zu kurz.");
        return;
    }

    const uint8_t* data =
        (const uint8_t*)message.rawData().data();
    uint16_t humidity =
        ((uint16_t)data[RH_BYTE_OFFSET] << 8) |
        data[RH_BYTE_OFFSET + 1];

    currentHumidity = (float)humidity;

    // A_CYC_FAN_SPEED:
    // Adresse 4353, Hardware-State-Bereich ab 4352.
    // Index im Read-Table: 63 + (4353 - 4352) = 64.
    // Der Wert wird als Prozentzahl geliefert.
    const int FAN_SPEED_BYTE_OFFSET = 64 * 2;

    uint16_t fanSpeed =
        ((uint16_t)data[FAN_SPEED_BYTE_OFFSET] << 8) |
        data[FAN_SPEED_BYTE_OFFSET + 1];

    currentFanSpeed = (float)fanSpeed;

    // Vallox Software-State:
    // 4609 = A_CYC_STATE
    // 4612 = A_CYC_BOOST_TIMER
    // 4613 = A_CYC_FIREPLACE_TIMER
    // 4614 = A_CYC_EXTRA_TIMER
    //
    // Im Read-Table liegt der Bereich ab Index 106.
    // Damit sind die 16-Bit-Werte an den Indizes:
    // STATE=107, BOOST_TIMER=110,
    // FIREPLACE_TIMER=111, EXTRA_TIMER=112.
    const int STATE_BYTE_OFFSET = 107 * 2;
    const int BOOST_TIMER_BYTE_OFFSET = 110 * 2;
    const int FIREPLACE_TIMER_BYTE_OFFSET = 111 * 2;
    const int EXTRA_TIMER_BYTE_OFFSET = 112 * 2;

    if (message.length() < EXTRA_TIMER_BYTE_OFFSET + 2) {
        Serial.println("Vallox-Antwort zu kurz für Profilstatus.");
        return;
    }

    uint16_t state =
        ((uint16_t)data[STATE_BYTE_OFFSET] << 8) |
        data[STATE_BYTE_OFFSET + 1];

    uint16_t boostTimer =
        ((uint16_t)data[BOOST_TIMER_BYTE_OFFSET] << 8) |
        data[BOOST_TIMER_BYTE_OFFSET + 1];

    uint16_t fireplaceTimer =
        ((uint16_t)data[FIREPLACE_TIMER_BYTE_OFFSET] << 8) |
        data[FIREPLACE_TIMER_BYTE_OFFSET + 1];

    uint16_t extraTimer =
        ((uint16_t)data[EXTRA_TIMER_BYTE_OFFSET] << 8) |
        data[EXTRA_TIMER_BYTE_OFFSET + 1];

    // Die Vallox-API behandelt zeitgesteuerte Profile
    // in dieser Priorität: EXTRA, FIREPLACE, BOOST.
    if (extraTimer > 0) {
        currentValloxProfile = VALLOX_PROFILE_EXTRA;
    } else if (fireplaceTimer > 0) {
        currentValloxProfile = VALLOX_PROFILE_FIREPLACE;
    } else if (boostTimer > 0) {
        currentValloxProfile = VALLOX_PROFILE_BOOST;
    } else if (state == 0) {
        currentValloxProfile = VALLOX_PROFILE_HOME;
    } else if (state == 1) {
        currentValloxProfile = VALLOX_PROFILE_AWAY;
    } else if (state == 2) {
        currentValloxProfile = VALLOX_PROFILE_AUTO;
    } else {
        currentValloxProfile = VALLOX_PROFILE_UNKNOWN;
    }

    if (currentValloxProfile == VALLOX_PROFILE_EXTRA) {
        previousValloxProfileTimer = extraTimer;
    } else if (currentValloxProfile == VALLOX_PROFILE_FIREPLACE) {
        previousValloxProfileTimer = fireplaceTimer;
    } else if (currentValloxProfile == VALLOX_PROFILE_BOOST) {
        previousValloxProfileTimer = boostTimer;
    } else {
        previousValloxProfileTimer = 0;
    }

    valloxHumidityResponseReceived = true;
}

bool readValloxHumidity()
{
    String valloxIP = getStoredValloxIP();

    if (valloxIP.isEmpty()) {
        Serial.println("Keine Vallox-IP gespeichert.");
        return false;
    }

    WebsocketsClient valloxWebsocket;

    Serial.print("Hole Vallox-Feuchte von ");
    Serial.print(valloxIP);
    Serial.println(" ...");

    valloxHumidityResponseReceived = false;
    currentHumidity = NAN;
    currentFanSpeed = NAN;

    valloxWebsocket.onMessage(onValloxHumidityMessage);

    String url = "ws://" + valloxIP + "/";

    valloxWebsocket.addHeader(
        "Origin",
        "http://" + valloxIP
    );

    valloxWebsocket.close();

    if (!valloxWebsocket.connect(url)) {

        Serial.println("Vallox-WebSocket-Verbindung fehlgeschlagen.");

        return false;
    }

    // Vallox WebSocket:
    // length = 3
    // command = READ_TABLES = 246
    // items = 0
    // checksum = 249
    const uint8_t request[] = {
        0x03, 0x00,
        0xF6, 0x00,
        0x00, 0x00,
        0xF9, 0x00
    };

    if (!valloxWebsocket.sendBinary(
            (const char*)request,
            sizeof(request))) {

        Serial.println("Vallox-Request konnte nicht gesendet werden.");

        valloxWebsocket.close();

        return false;
    }

    unsigned long start = millis();

    while (!valloxHumidityResponseReceived &&
           millis() - start < 2000) {

        valloxWebsocket.poll();

        delay(5);
    }

    valloxWebsocket.close();

    if (!valloxHumidityResponseReceived) {

        Serial.println("Keine Vallox-Feuchteantwort erhalten.");

        return false;
    }

    valloxWebsocket.close();

    Serial.print("Vallox-Feuchte: ");
    Serial.print(currentHumidity, 1);
    Serial.println(" % rF");

    return true;
}


bool writeValloxValues(
    const uint16_t* addresses,
    const uint16_t* values,
    size_t count
)
{
    if (count == 0 || count > 16) {
        Serial.println("Ungültige Anzahl von Vallox-Schreibwerten.");
        return false;
    }

    String valloxIP = getStoredValloxIP();

    if (valloxIP.isEmpty()) {
        Serial.println("Keine Vallox-IP gespeichert.");
        return false;
    }

    WebsocketsClient valloxWebsocket;

    valloxWebsocket.addHeader(
        "Origin",
        "http://" + valloxIP
    );

    String url = "ws://" + valloxIP + "/";

    if (!valloxWebsocket.connect(url)) {
        Serial.println("Vallox-WebSocket-Verbindung zum Schreiben fehlgeschlagen.");
        return false;
    }

    // Vallox WRITE_DATA:
    // length = N * 2 + 2
    // command = 0xF900
    // je Wert: Adresse + Wert, jeweils Little Endian
    // checksum = Summe aller 16-Bit-Wörter vor der Checksumme
    const uint16_t command = 0x00F9;

    size_t payloadLength = count * 2 + 2;
    size_t byteLength = 2 + 2 + (count * 4) + 2;

    uint8_t* payload = (uint8_t*)malloc(byteLength);

    if (payload == nullptr) {
        valloxWebsocket.close();
        Serial.println("Speicher für Vallox-Schreibanforderung konnte nicht reserviert werden.");
        return false;
    }

    size_t index = 0;

    uint16_t length = (uint16_t)payloadLength;

    payload[index++] = length & 0xFF;
    payload[index++] = (length >> 8) & 0xFF;

    payload[index++] = command & 0xFF;
    payload[index++] = (command >> 8) & 0xFF;

    uint32_t checksum = length + command;

    for (size_t i = 0; i < count; i++) {

        uint16_t address = addresses[i];
        uint16_t value = values[i];

        payload[index++] = address & 0xFF;
        payload[index++] = (address >> 8) & 0xFF;

        payload[index++] = value & 0xFF;
        payload[index++] = (value >> 8) & 0xFF;

        checksum += address;
        checksum += value;
    }

    uint16_t checksum16 = checksum & 0xFFFF;

    payload[index++] = checksum16 & 0xFF;
    payload[index++] = (checksum16 >> 8) & 0xFF;

    Serial.print("Vallox-Schreibanforderung: ");

    for (size_t i = 0; i < byteLength; i++) {
        if (payload[i] < 0x10) {
            Serial.print("0");
        }
        Serial.print(payload[i], HEX);
        Serial.print(" ");
    }

    Serial.println();

    bool responseReceived = false;
    bool responseOk = false;

    valloxWebsocket.onMessage(
        [&](WebsocketsMessage message) {

            if (!message.isBinary()) {
                return;
            }

            const uint8_t* data =
                (const uint8_t*)message.rawData().data();

            // Vallox bestätigt erfolgreiche Schreibvorgänge
            // mit: 02 00 F5 00 F7 00
            if (message.length() >= 6 &&
                data[0] == 0x02 &&
                data[1] == 0x00 &&
                data[2] == 0xF5 &&
                data[3] == 0x00 &&
                data[4] == 0xF7 &&
                data[5] == 0x00) {

                responseOk = true;
            }

            responseReceived = true;
        }
    );

    bool sent = valloxWebsocket.sendBinary(
        (const char*)payload,
        byteLength
    );

    free(payload);

    if (!sent) {
        Serial.println("Vallox-Schreibanforderung konnte nicht gesendet werden.");
        valloxWebsocket.close();
        return false;
    }

    unsigned long start = millis();
    while (!responseReceived &&
           millis() - start < 1000) {

        valloxWebsocket.poll();

        delay(5);
    }

    valloxWebsocket.close();

    if (responseOk) {
        Serial.println("Vallox-Schreibanforderung bestätigt.");
        return true;
    }

    if (responseReceived) {
        Serial.println("Vallox hat die Schreibanforderung abgelehnt.");
    } else {
        Serial.println("Keine Antwort auf Vallox-Schreibanforderung erhalten.");
    }

    return false;
}


bool setValloxProfile(
    ValloxProfile profile,
    unsigned int durationMinutes = 0
)
{
    const uint16_t A_CYC_STATE = 4609;
    const uint16_t A_CYC_BOOST_TIMER = 4612;
    const uint16_t A_CYC_FIREPLACE_TIMER = 4613;
    const uint16_t A_CYC_EXTRA_TIMER = 4614;
    const uint16_t A_CYC_BOOST_TIMER_ENABLED = 21766;
    const uint16_t A_CYC_FIREPLACE_TIMER_ENABLED = 21767;
    const uint16_t A_CYC_EXTRA_TIMER_ENABLED = 21772;

    uint16_t addresses[7];
    uint16_t values[7];
    size_t count = 0;

    switch (profile) {

        case VALLOX_PROFILE_HOME:
            addresses[count] = A_CYC_STATE;
            values[count++] = 0;

            addresses[count] = A_CYC_BOOST_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_FIREPLACE_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_EXTRA_TIMER;
            values[count++] = 0;
            break;

        case VALLOX_PROFILE_AWAY:
            addresses[count] = A_CYC_STATE;
            values[count++] = 1;

            addresses[count] = A_CYC_BOOST_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_FIREPLACE_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_EXTRA_TIMER;
            values[count++] = 0;
            break;

        case VALLOX_PROFILE_AUTO:
            addresses[count] = A_CYC_STATE;
            values[count++] = 2;

            addresses[count] = A_CYC_BOOST_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_FIREPLACE_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_EXTRA_TIMER;
            values[count++] = 0;
            break;

        case VALLOX_PROFILE_BOOST:
            addresses[count] = A_CYC_BOOST_TIMER;
            values[count++] = 30;

            addresses[count] = A_CYC_FIREPLACE_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_EXTRA_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_BOOST_TIMER_ENABLED;
            values[count++] = 1;
            break;

        case VALLOX_PROFILE_FIREPLACE:
            addresses[count] = A_CYC_BOOST_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_FIREPLACE_TIMER;
            values[count++] =
                durationMinutes > 0 ? durationMinutes : 15;

            addresses[count] = A_CYC_EXTRA_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_FIREPLACE_TIMER_ENABLED;
            values[count++] = 1;
            break;

        case VALLOX_PROFILE_EXTRA:
            addresses[count] = A_CYC_BOOST_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_FIREPLACE_TIMER;
            values[count++] = 0;

            addresses[count] = A_CYC_EXTRA_TIMER;
            values[count++] =
                durationMinutes > 0 ? durationMinutes : 90;

            addresses[count] = A_CYC_EXTRA_TIMER_ENABLED;
            values[count++] = 1;
            break;

        default:
            Serial.println("Vallox-Profil kann nicht gesetzt werden.");
            return false;
    }

    Serial.print("Setze Vallox-Profil auf ");
    Serial.println(valloxProfileName(profile));

    const int MAX_PROFILE_ATTEMPTS = 3;
    const int MAX_READBACK_ATTEMPTS = 2;
    const unsigned long PROFILE_VERIFY_DELAY_MS = 1000;
    const unsigned long PROFILE_READBACK_RETRY_DELAY_MS = 250;

    for (int attempt = 1; attempt <= MAX_PROFILE_ATTEMPTS; attempt++) {

        if (attempt > 1) {
            Serial.print(">>> Vallox-Profil wird erneut gesetzt (Versuch ");
            Serial.print(attempt);
            Serial.print("/");
            Serial.print(MAX_PROFILE_ATTEMPTS);
            Serial.println(").");
        }

        if (!writeValloxValues(addresses, values, count)) {
            Serial.println(">>> Vallox-Schreiben fehlgeschlagen.");
            continue;
        }

        // Der Vallox etwas Zeit geben, den neuen Zustand
        // tatsächlich zu übernehmen.
        delay(PROFILE_VERIFY_DELAY_MS);

        // Den aktuell wirksamen Vallox-Modus auslesen.
        // Ein fehlgeschlagener Readback darf NICHT direkt zu
        // einem erneuten Schreibvorgang führen. Stattdessen
        // versuchen wir nur den Readback noch einmal.
        bool readbackSucceeded = false;

        for (int readbackAttempt = 1;
             readbackAttempt <= MAX_READBACK_ATTEMPTS;
             readbackAttempt++) {

            if (readValloxHumidity()) {
                readbackSucceeded = true;
                break;
            }

            Serial.println(">>> Vallox-Readback fehlgeschlagen.");

            if (readbackAttempt < MAX_READBACK_ATTEMPTS) {
                delay(PROFILE_READBACK_RETRY_DELAY_MS);
            }
        }

        // Der Write wurde von der Vallox bestätigt. Wenn der
        // Readback trotzdem nicht möglich war, schreiben wir
        // NICHT blind noch einmal.
        if (!readbackSucceeded) {
            Serial.println(">>> Vallox-Schreiben wurde bestätigt,");
            Serial.println(">>> aber der Readback war nicht möglich.");
            Serial.println(">>> Kein erneuter Schreibversuch.");
            return true;
        }

        if (currentValloxProfile == profile) {
            Serial.print(">>> Vallox-Profil verifiziert: ");
            Serial.println(valloxProfileName(profile));
            return true;
        }

        Serial.print(">>> Vallox-Profil stimmt nicht: erwartet ");
        Serial.print(valloxProfileName(profile));
        Serial.print(", gelesen ");
        Serial.println(valloxProfileName(currentValloxProfile));
    }

    Serial.print(">>> FEHLER: Vallox-Profil konnte nach ");
    Serial.print(MAX_PROFILE_ATTEMPTS);
    Serial.println(" Schreibversuchen nicht verifiziert werden.");

    return false;
}


void updateHumidityHistory()
{
    unsigned long now = millis();

    unsigned long intervalMs =
        boostConfig.intervalSeconds * 1000UL;

    if (lastHumidityMeasurement != 0 &&
        now - lastHumidityMeasurement < intervalMs) {

        return;
    }

    lastHumidityMeasurement = now;

    if (!readValloxHumidity()) {
        return;
    }

    // Feuchte und Lüfterleistung gemeinsam für den Verlauf erfassen.
    recordGraphSample(currentHumidity, currentFanSpeed);

    // Alte Werte aus der Historie entfernen.
    cleanupHumidityHistory();

    // Die Referenz wird ausschließlich aus der bereits
    // vorhandenen Historie gebildet.
    // Der aktuelle Messwert ist zu diesem Zeitpunkt noch
    // NICHT Bestandteil der Referenz.
    float average = getHumidityAverage();

    // Die manuelle Sperre muss auch dann geprüft werden, wenn die alte
    // Vergleichshistorie inzwischen vollständig aus dem Zeitfenster gefallen ist.
    if (boostState == BOOST_RECOVERY && boostRestartLocked) {
        float lockReleaseLimit = floor(
            boostReferenceHumidity + boostConfig.offThreshold
        );

        if (currentHumidity <= lockReleaseLimit) {
            boostRestartLocked = false;
            Serial.println();
            Serial.println(">>> Ursprüngliche BOOST-Ausschaltschwelle unterschritten.");
            Serial.println(">>> Wiedereinschaltsperre aufgehoben; RECOVERY läuft normal weiter.");
        } else {
            addHumiditySample(currentHumidity);
            Serial.print(">>> Manuelle BOOST-Sperre aktiv bis höchstens ");
            Serial.print(lockReleaseLimit, 0);
            Serial.println(" % rF.");
            return;
        }
    }

    Serial.println();
    Serial.println();
    Serial.println("=== Feuchte-Historie ===");

    Serial.print("Aktuell: ");
    Serial.print(currentHumidity, 1);
    Serial.println(" % rF");

    Serial.print("Durchschnitt: ");

    if (isnan(average)) {
        Serial.println("-");
    } else {
        Serial.print(average, 1);
        Serial.println(" % rF");
    }

    if (!isnan(average)) {

        float deviation =
            currentHumidity - average;

        Serial.print("Abweichung: ");

        if (deviation >= 0.0) {
            Serial.print("+");
        }

        Serial.print(deviation, 1);
        Serial.println(" % rF");

        // ====================================================
        // NORMAL
        // ====================================================

        if (boostState == BOOST_NORMAL) {

            float boostOnLimit =
                ceil(
                    average +
                    boostConfig.onThreshold
                );

            Serial.print("BOOST-Einschaltgrenze: ");
            Serial.print(boostOnLimit, 0);
            Serial.println(" % rF");

            if (!isHumidityHistoryReady()) {
                Serial.print("Historie noch nicht freigegeben: ");
                Serial.print(humidityHistoryCount);
                Serial.print(" von mindestens ");
                Serial.print(MINIMUM_HUMIDITY_SAMPLES);
                Serial.print(" Messwerten; zeitliche Abdeckung: ");
                Serial.print(getHistoryDurationMinutes(), 1);
                Serial.print(" von ");
                Serial.print(boostConfig.historyMinutes);
                Serial.println(" Minuten.");
            }

            if (isHumidityHistoryReady() &&
                currentHumidity >= boostOnLimit) {

                // Die Referenz wird genau jetzt eingefroren.
                // Der auslösende aktuelle Messwert wird NICHT
                // in die Referenzhistorie aufgenommen.
                boostReferenceHumidity = average;

                // Das aktuelle Vallox-Profil wird jetzt gemerkt.
                // Es wird später nach dem echten BOOST wieder
                // hergestellt.
                previousValloxProfile =
                    currentValloxProfile;

                Serial.println();
                Serial.println(">>> BOOST wird eingeschaltet.");

                Serial.print(">>> Vallox-Profil vor BOOST: ");
                Serial.println(
                    valloxProfileName(
                        previousValloxProfile
                    )
                );

                if (setValloxProfile(VALLOX_PROFILE_BOOST)) {
                    boostState = BOOST_ACTIVE;
                    currentValloxProfile = VALLOX_PROFILE_BOOST;
                    Serial.println(">>> Vallox wurde auf BOOST geschaltet.");
                } else {
                    boostReferenceHumidity = NAN;
                    previousValloxProfile = VALLOX_PROFILE_UNKNOWN;
                    previousValloxProfileTimer = 0;

                    Serial.println(">>> FEHLER: Vallox konnte nicht auf BOOST geschaltet werden.");
                    Serial.println(">>> BOOST bleibt ausgeschaltet.");
                }

                Serial.print(">>> BOOST-REFERENZ: ");
                Serial.print(
                    boostReferenceHumidity,
                    1
                );
                Serial.println(" % rF");

                Serial.print(">>> Aktueller Wert: ");
                Serial.print(currentHumidity, 1);
                Serial.println(" % rF");

                return;
            }
        }

        // ====================================================
        // BOOST
        // ====================================================

        else if (boostState == BOOST_ACTIVE) {

            float boostOffLimit =
                floor(
                    boostReferenceHumidity +
                    boostConfig.offThreshold
                );

            Serial.print("BOOST-Ausschaltgrenze: ");
            Serial.print(boostOffLimit, 0);
            Serial.println(" % rF");

            if (currentHumidity <= boostOffLimit) {

                boostState = BOOST_RECOVERY;

                recoveryStartedAt = millis();

                Serial.println();
                Serial.println(">>> BOOST würde ausschalten.");

                Serial.print(">>> BOOST-REFERENZ war: ");
                Serial.print(
                    boostReferenceHumidity,
                    1
                );
                Serial.println(" % rF");

                Serial.println(
                    ">>> RECOVERY beginnt."
                );
                Serial.println(
                    ">>> Alte BOOST-Referenz bleibt aktiv."
                );

                ValloxProfile restoreProfile =
                    previousValloxProfile;

                if (restoreProfile == VALLOX_PROFILE_BOOST ||
                    restoreProfile == VALLOX_PROFILE_UNKNOWN) {
                    restoreProfile = VALLOX_PROFILE_HOME;
                }

                if (setValloxProfile(
            restoreProfile,
            previousValloxProfileTimer
        )) {
                    currentValloxProfile = restoreProfile;

                    Serial.print(
                        ">>> Vallox wurde auf "
                    );
                    Serial.print(
                        valloxProfileName(restoreProfile)
                    );
                    Serial.println(
                        " zurückgeschaltet."
                    );
                } else {
                    Serial.println(
                        ">>> FEHLER: Vallox-Profil konnte nach BOOST nicht wiederhergestellt werden."
                    );
                }

                // Der aktuelle Messwert gehört bereits zur
                // Zeit NACH BOOST und darf deshalb wieder in
                // den Ringpuffer aufgenommen werden.
                addHumiditySample(currentHumidity);

                // Die alte Referenz bleibt für RECOVERY erhalten.
                return;
            }

            // Während BOOST bleibt die Vallox ebenfalls auf BOOST.
            // Ein externes Vallox-Wochenprogramm kann den Modus
            // zwischen zwei Messzyklen verändern. Solange die
            // Ausschaltbedingung noch nicht erfüllt ist, stellen
            // wir BOOST dann wieder her.
            if (currentValloxProfile != VALLOX_PROFILE_BOOST) {

                Serial.println();
                Serial.println(
                    ">>> Vallox ist nicht mehr auf BOOST."
                );
                Serial.print(
                    ">>> Gelesener Vallox-Modus: "
                );
                Serial.println(
                    valloxProfileName(currentValloxProfile)
                );
                Serial.println(
                    ">>> BOOST bleibt wegen der Feuchte aktiv."
                );

                if (setValloxProfile(VALLOX_PROFILE_BOOST)) {
                    currentValloxProfile = VALLOX_PROFILE_BOOST;

                    Serial.println(
                        ">>> Vallox wurde wieder auf BOOST geschaltet."
                    );
                } else {
                    Serial.println(
                        ">>> FEHLER: Vallox konnte nicht wieder auf BOOST geschaltet werden."
                    );
                }
            }

            // Während BOOST werden die Messwerte nicht in die
            // NORMAL-Referenzhistorie übernommen.
            return;
        }

        // ====================================================
        // RECOVERY
        // ====================================================

        else if (boostState == BOOST_RECOVERY) {

            // Die alte BOOST-Referenz bleibt auch während
            // RECOVERY die Entscheidungsbasis.
            float recoveryBoostOnLimit =
                ceil(
                    boostReferenceHumidity +
                    boostConfig.onThreshold
                );

            Serial.print(
                "RECOVERY-BOOST-Einschaltgrenze: "
            );
            Serial.print(
                recoveryBoostOnLimit,
                0
            );
            Serial.println(" % rF");

            // Zweite Dusche / erneuter Feuchtesprung:
            // wieder BOOST, solange die alte Referenz gilt.
            if (currentHumidity >=
                recoveryBoostOnLimit) {

                Serial.println();
                Serial.println(
                    ">>> BOOST wird erneut eingeschaltet."
                );

                if (setValloxProfile(VALLOX_PROFILE_BOOST)) {
                    boostState = BOOST_ACTIVE;
                    currentValloxProfile = VALLOX_PROFILE_BOOST;
                    Serial.println(
                        ">>> Vallox wurde erneut auf BOOST geschaltet."
                    );

                    Serial.println(
                        ">>> RECOVERY wurde wegen "
                        "erneutem Feuchtesprung beendet."
                    );
                } else {
                    Serial.println(
                        ">>> FEHLER: Vallox konnte nicht erneut auf BOOST geschaltet werden."
                    );
                    Serial.println(
                        ">>> RECOVERY bleibt aktiv und wird beim nächsten Messzyklus erneut geprüft."
                    );
                }

                Serial.print(
                    ">>> BOOST-REFERENZ bleibt: "
                );
                Serial.print(
                    boostReferenceHumidity,
                    1
                );
                Serial.println(" % rF");

                Serial.print(
                    ">>> Aktueller Wert: "
                );
                Serial.print(
                    currentHumidity,
                    1
                );
                Serial.println(" % rF");

                // Auch hier wird der aktuelle erhöhte Wert
                // NICHT in die Referenzhistorie aufgenommen.
                return;
            }

            // Während RECOVERY werden neue Messwerte wieder
            // in den Ringpuffer aufgenommen.
            addHumiditySample(currentHumidity);

            // RECOVERY endet NICHT nach einer bloß verstrichenen
            // Zeit. Erst wenn der älteste aktuell vorhandene
            // Messwert aus RECOVERY stammt, ist die alte
            // Vor-BOOST-Historie vollständig herausgerollt.
            if (isRecoveryHistoryRebuilt()) {

                boostState = BOOST_NORMAL;

                Serial.println();
                Serial.println(
                    ">>> RECOVERY beendet."
                );

                Serial.println(
                    ">>> Historie vollständig mit "
                    "neuen Messwerten erneuert."
                );

                // Die alte BOOST-Referenz wird jetzt nicht mehr
                // benötigt. Beim nächsten NORMAL-Zyklus wird die
                // neue Referenz aus der erneuerten Historie gebildet.
                boostReferenceHumidity = NAN;
                previousValloxProfile =
                    VALLOX_PROFILE_UNKNOWN;

                previousValloxProfileTimer = 0;
            }

            return;
        }
    }

    // Nur im NORMAL-Zustand wird die laufende Referenzhistorie
    // mit dem aktuellen Messwert erweitert.
    addHumiditySample(currentHumidity);

    float updatedAverage = getHumidityAverage();

    float historyDurationMinutes = 0.0;

    if (humidityHistoryCount >= 2) {

        unsigned long historyDurationMs =
            humidityHistory[humidityHistoryCount - 1].timestamp -
            humidityHistory[0].timestamp;

        historyDurationMinutes =
            historyDurationMs / 60000.0;
    }

    Serial.print("Historie: ");
    Serial.print(historyDurationMinutes, 1);
    Serial.print(" Minuten · ");
    Serial.print(humidityHistoryCount);
    Serial.println(" Messwerte");

    Serial.print("Vergleichszeitraum: ");
    Serial.print(boostConfig.historyMinutes);
    Serial.println(" Minuten");

    if (!isnan(updatedAverage)) {

        Serial.print("Aktueller Referenz-Durchschnitt: ");
        Serial.print(updatedAverage, 1);
        Serial.println(" % rF");
    }
}



void loadBoostConfig()
{
    boostPreferences.begin("boost", true);

    boostConfig.onThreshold =
        boostPreferences.getFloat(
            "onThreshold",
            DEFAULT_BOOST_ON_THRESHOLD
        );

    boostConfig.offThreshold =
        boostPreferences.getFloat(
            "offThreshold",
            DEFAULT_BOOST_OFF_THRESHOLD
        );

    boostConfig.intervalSeconds =
        boostPreferences.getULong(
            "intervalSeconds",
            DEFAULT_INTERVAL_SECONDS
        );

    boostConfig.historyMinutes =
        boostPreferences.getULong(
            "historyMinutes",
            DEFAULT_HISTORY_MINUTES
        );

    boostPreferences.end();
}

void saveBoostConfig()
{
    boostPreferences.begin("boost", false);

    boostPreferences.putFloat(
        "onThreshold",
        boostConfig.onThreshold
    );

    boostPreferences.putFloat(
        "offThreshold",
        boostConfig.offThreshold
    );

    boostPreferences.putULong(
        "intervalSeconds",
        boostConfig.intervalSeconds
    );

    boostPreferences.putULong(
        "historyMinutes",
        boostConfig.historyMinutes
    );

    boostPreferences.end();
}

int getRequiredHistorySamples()
{
    unsigned long interval =
        boostConfig.intervalSeconds;

    unsigned long historySeconds =
        boostConfig.historyMinutes * 60UL;

    int requiredSamples =
        (historySeconds + interval - 1) / interval;

    return requiredSamples + 2;
}


String getDeviceId()
{
    uint64_t chipid = ESP.getEfuseMac();

    uint32_t low = (uint32_t)(chipid & 0xFFFFFFFF);

    char buffer[9];
    snprintf(buffer, sizeof(buffer), "%08X", low);

    return String(buffer + 4);
}


String getAPName()
{
    return String(AP_PREFIX) + getDeviceId();
}


String htmlEscape(const String& input)
{
    String output = input;

    output.replace("&", "&amp;");
    output.replace("<", "&lt;");
    output.replace(">", "&gt;");
    output.replace("\"", "&quot;");
    output.replace("'", "&#39;");

    return output;
}

String getStoredValloxIP()
{
    preferences.begin("vallox", true);

    String ip = preferences.getString("ip", "");

    preferences.end();

    return ip;
}


void saveValloxIP(const String& ip)
{
    preferences.begin("vallox", false);

    preferences.putString("ip", ip);

    preferences.end();
}


void clearValloxIP()
{
    preferences.begin("vallox", false);

    preferences.remove("ip");

    preferences.end();
}


// ============================================================
// HTML
// ============================================================

String pageHeader(const String& title, bool wide = false)
{
    String html;

    html += "<!DOCTYPE html>";
    html += "<html lang='de'>";
    html += "<head>";

    html += "<meta charset='UTF-8'>";
    html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
    html += "<meta name='theme-color' content='#1976d2'>";

    html += "<link rel='manifest' href='/manifest.json'>";

    html += "<title>";
    html += htmlEscape(title);
    html += "</title>";

    html += "<style>";

    html += "body{font-family:Arial,sans-serif;";
    html += "background:#f2f4f7;margin:0;padding:20px;color:#222;}";

    html += ".container{max-width:600px;margin:0 auto;}";
    html += ".container.graph-container{max-width:1100px;}";

    html += ".card{background:white;border-radius:12px;";
    html += "padding:20px;margin-bottom:20px;";
    html += "box-shadow:0 2px 8px rgba(0,0,0,.08);}";

    html += "h1{font-size:1.5rem;margin-top:0;}";

    html += "h2{font-size:1.1rem;}";

    html += "input,select{width:100%;box-sizing:border-box;";
    html += "padding:12px;margin:6px 0 14px;";
    html += "border:1px solid #ccc;border-radius:8px;";
    html += "font-size:1rem;}";

    html += "button,.button{display:inline-block;";
    html += "background:#1976d2;color:white;border:0;";
    html += "border-radius:8px;padding:12px 18px;";
    html += "text-decoration:none;font-size:1rem;";
    html += "cursor:pointer;}";

    html += ".secondary{background:#666;}";

    html += ".success{color:#176b2c;}";

    html += ".error{color:#a30000;}";

    html += ".info{color:#555;}";

    html += ".small{font-size:.9rem;color:#666;}";

    html += ".ip{font-size:1.3rem;font-weight:bold;}";

    html += ".status-grid,.detail-grid{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin:12px 0;}";

    html += ".status-grid>div,.detail-grid>div{background:#f7f8fa;border-radius:8px;padding:12px;}";

    html += ".detail-grid>.button{justify-self:start;align-self:center;}";

    html += ".status-grid span,.detail-grid span{display:block;font-size:.85rem;color:#666;margin-bottom:4px;}";

    html += ".status-grid strong,.detail-grid strong{font-size:1.05rem;}";

    html += "@media(max-width:480px){.status-grid,.detail-grid{grid-template-columns:1fr;}}";

    html += "</style>";

    html += "</head>";

    html += "<body>";
    html += wide
        ? "<div class='container graph-container'>"
        : "<div class='container'>";

    return html;
}


String pageFooter()
{
    String html;

    html += "</div>";
    html += "</body>";
    html += "</html>";

    return html;
}


// ============================================================
// WLAN-Konfiguration
// ============================================================

void saveConfig(const String& ssid, const String& password)
{
    preferences.begin("wifi", false);

    preferences.putString("ssid", ssid);
    preferences.putString("password", password);

    preferences.end();

    // Direkt nach dem Speichern wieder auslesen.
    // Damit sehen wir, ob die Preferences tatsächlich geschrieben wurden.
    String verifySSID;
    String verifyPassword;

    preferences.begin("wifi", true);
    verifySSID = preferences.getString("ssid", "");
    verifyPassword = preferences.getString("password", "");
    preferences.end();

    Serial.println("=== WLAN-Speicherung geprüft ===");
    Serial.print("Gespeicherte SSID: ");
    Serial.println(verifySSID.isEmpty() ? "<leer>" : verifySSID);
    Serial.print("Gespeichertes Passwort vorhanden: ");
    Serial.println(verifyPassword.isEmpty() ? "NEIN" : "JA");
}


bool loadConfig(String& ssid, String& password)
{
    preferences.begin("wifi", true);

    ssid = preferences.getString("ssid", "");
    password = preferences.getString("password", "");

    preferences.end();

    Serial.println();
    Serial.println("=== Gespeicherte WLAN-Daten ===");
    Serial.print("SSID: ");
    if (ssid.isEmpty()) {
        Serial.println("<leer>");
    } else {
        Serial.println(ssid);
    }

    Serial.print("Passwort vorhanden: ");
    Serial.println(password.isEmpty() ? "NEIN" : "JA");

    return !ssid.isEmpty();
}


void clearConfig()
{
    preferences.begin("wifi", false);

    preferences.clear();

    preferences.end();
}


// ============================================================
// mDNS
// ============================================================

bool startMDNS()
{
    if (MDNS.begin(MDNS_HOSTNAME)) {

        MDNS.addService("http", "tcp", 80);

        Serial.print("mDNS aktiv: http://");
        Serial.print(MDNS_HOSTNAME);
        Serial.println(".local/");

        return true;
    }

    Serial.println("mDNS konnte nicht gestartet werden.");

    return false;
}


// ============================================================
// WLAN-Verbindung
// ============================================================



bool connectToWiFi()
{
    String ssid;
    String password;

    if (!loadConfig(ssid, password)) {

        Serial.println("Keine WLAN-Konfiguration gespeichert.");

        return false;
    }

    Serial.println();
    Serial.println("Verbinde mit gespeichertem WLAN:");
    Serial.println(ssid);

    // --------------------------------------------------------
    // WLAN-Modus vorbereiten
    // --------------------------------------------------------

    if (setupMode) {

        // Während der Einrichtung muss der Setup-AP erreichbar bleiben.
        WiFi.mode(WIFI_AP_STA);

    } else {

        // Im Normalbetrieb ausschließlich als WLAN-Client arbeiten.
        WiFi.mode(WIFI_STA);
    }

    Serial.println();
    Serial.println("WLAN-Initialisierung:");
    Serial.print("WiFi-Modus: ");
    Serial.println(WiFi.getMode());
    Serial.print("MAC: ");
    Serial.println(WiFi.macAddress());

    // --------------------------------------------------------
    // Maximal zwei saubere Verbindungsversuche
    // --------------------------------------------------------

//    int maxAttempts = setupMode ? 1 : 2;
    int maxAttempts = 2;

    for (int attempt = 1; attempt <= maxAttempts; attempt++) {

        Serial.println();
        Serial.print("WLAN-Verbindungsversuch ");
        Serial.print(attempt);
        Serial.println(" von 2");

        // Vor dem zweiten Versuch im Normalbetrieb:
        // WLAN komplett neu initialisieren.
        if (attempt == 2 && !setupMode) {

            Serial.println("Setze WLAN komplett zurück ...");

            WiFi.mode(WIFI_OFF);
            delay(250);

            // Im Normalbetrieb nur die WLAN-Client-Schnittstelle starten.
            WiFi.mode(WIFI_STA);
            delay(250);

        } else if (setupMode) {

            // Im Setup-Modus nur die STA-Schnittstelle
            // zurücksetzen. Der Setup-AP bleibt aktiv.
            Serial.println("Setze WLAN-STA zurück ...");

            WiFi.enableSTA(false);
            delay(250);
            Serial.print("WiFi-Status nach STA-off: ");
            Serial.println(WiFi.status());

            WiFi.enableSTA(true);
            delay(250);

            Serial.print("WiFi-Status nach STA-on: ");
            Serial.println(WiFi.status());

        } else {

            // Normalbetrieb: erster Versuch.
            WiFi.disconnect(false, false);
            delay(250);
        }

        Serial.print("WiFi-Status vor begin: ");
        Serial.println(WiFi.status());

        WiFi.begin(ssid.c_str(), password.c_str());

        Serial.print("WiFi-Status nach begin: ");
        Serial.println(WiFi.status());


        unsigned long start = millis();

        bool verbunden = false;
        bool fehlgeschlagen = false;

        while (millis() - start < 5000) {

            int status = WiFi.status();

            if (status == WL_CONNECTED) {

                verbunden = true;
                break;
            }

            if (status == WL_CONNECT_FAILED) {

                fehlgeschlagen = true;
                break;
            }

            delay(100);
        }

        // ----------------------------------------------------
        // Ergebnis des Versuchs
        // ----------------------------------------------------

        if (verbunden) {

            Serial.println("WLAN verbunden.");

            Serial.print("SSID: ");
            Serial.println(WiFi.SSID());

            Serial.print("IP: ");
            Serial.println(WiFi.localIP());

            Serial.print("RSSI: ");
            Serial.print(WiFi.RSSI());
            Serial.println(" dBm");

            return true;
        }

        if (fehlgeschlagen) {

            Serial.println("WL_CONNECT_FAILED (Status 4) erkannt.");

        } else {

            Serial.println("Zeitlimit von 5 Sekunden erreicht.");
            Serial.print("Letzter WLAN-Status: ");
            Serial.println(WiFi.status());
        }

        if (attempt < 2) {

            Serial.println("Starte nächsten Verbindungsversuch ...");
        }
    }

    // --------------------------------------------------------
    // Beide Versuche fehlgeschlagen:
    // Bisherige Diagnose mit WLAN-Scan
    // --------------------------------------------------------

    Serial.println();
    Serial.println("Beide WLAN-Verbindungsversuche fehlgeschlagen.");

    Serial.print("WiFi.status() = ");
    Serial.println(WiFi.status());

    Serial.println();
    Serial.println("Suche gespeichertes WLAN ...");

    int n = WiFi.scanNetworks();

    bool gefunden = false;

    for (int i = 0; i < n; i++) {

        if (WiFi.SSID(i) == ssid) {

            gefunden = true;

            Serial.print("Gespeichertes WLAN gefunden: ");
            Serial.println(WiFi.SSID(i));

            Serial.print("RSSI: ");
            Serial.print(WiFi.RSSI(i));
            Serial.println(" dBm");

            Serial.print("Kanal: ");
            Serial.println(WiFi.channel(i));

            Serial.print("Verschlüsselung: ");
            Serial.println(WiFi.encryptionType(i));

            break;
        }
    }

    if (!gefunden) {

        Serial.print("Gespeichertes WLAN NICHT gefunden: ");
        Serial.println(ssid);
    }

    WiFi.scanDelete();

    if (setupMode) {

        WiFi.disconnect(false);

    } else {

        WiFi.disconnect(true);
    }

    return false;
}




// ============================================================
// Setup-Modus
// ============================================================

void startSetupMode()
{
    setupMode = true;

    WiFi.mode(WIFI_AP_STA);

    String apName = getAPName();

    WiFi.softAP(apName.c_str(), AP_PASSWORD);
    setupApStartedAt = millis();
    setupApTimedOut = false;

    IPAddress apIP = WiFi.softAPIP();

    dnsServer.start(DNS_PORT, "*", apIP);

    Serial.println();
    Serial.println("========================================");
    Serial.println("Vallox BOOST Setup");
    Serial.println("========================================");

    Serial.print("Setup-AP: ");
    Serial.println(apName);

    Serial.print("Setup-IP: ");
    Serial.println(apIP);

    Serial.println();
    Serial.println("Mit diesem WLAN verbinden:");
    Serial.println(apName);

    Serial.println("Dann Browser öffnen:");
    Serial.println("http://192.168.4.1");

    Serial.println();
}


// ============================================================
// Vallox HTTP-Test
// ============================================================

// Schneller Vorabtest: Ist TCP-Port 80 erreichbar?
// Dieser Test macht noch keinen HTTP-Request.
bool checkValloxPort80(const IPAddress& ip)
{
    WiFiClient client;

    // Kurz halten: Bei einem nicht belegten Host soll der Scan
    // nicht 300 ms oder länger pro IP blockieren.
    client.setTimeout(30);

    if (!client.connect(ip, 80, 30)) {
        return false;
    }

    client.stop();
    return true;
}


bool decompressGzip(const uint8_t* gzipData, size_t gzipLength,
                    String& output)
{
    // Mindestgröße für GZIP:
    // 10 Byte Header + mindestens 8 Byte Trailer
    if (gzipLength < 18) {
        return false;
    }

    // GZIP-Signatur
    if (gzipData[0] != 0x1F || gzipData[1] != 0x8B) {
        return false;
    }

    // Kompressionsmethode muss DEFLATE sein
    if (gzipData[2] != 0x08) {
        return false;
    }

    uint8_t flags = gzipData[3];

    // Header beginnt mit 10 Byte
    size_t deflateStart = 10;

    // FEXTRA
    if (flags & 0x04) {

        if (deflateStart + 2 > gzipLength) {
            return false;
        }

        uint16_t extraLength =
            gzipData[deflateStart] |
            ((uint16_t)gzipData[deflateStart + 1] << 8);

        deflateStart += 2;

        if (deflateStart + extraLength > gzipLength) {
            return false;
        }

        deflateStart += extraLength;
    }

    // FNAME
    if (flags & 0x08) {

        while (deflateStart < gzipLength &&
               gzipData[deflateStart] != 0) {

            deflateStart++;
        }

        if (deflateStart >= gzipLength) {
            return false;
        }

        deflateStart++;
    }

    // FCOMMENT
    if (flags & 0x10) {

        while (deflateStart < gzipLength &&
               gzipData[deflateStart] != 0) {

            deflateStart++;
        }

        if (deflateStart >= gzipLength) {
            return false;
        }

        deflateStart++;
    }

    // FHCRC
    if (flags & 0x02) {

        if (deflateStart + 2 > gzipLength) {
            return false;
        }

        deflateStart += 2;
    }
    // Die letzten 8 Bytes sind CRC32 + ISIZE.
    if (deflateStart >= gzipLength - 8) {
        return false;
    }

    size_t deflateLength =
        gzipLength - deflateStart - 8;

    // Für config.js reichen 512 Byte locker.
    uint8_t* outputBuffer = (uint8_t*)malloc(512);

    if (outputBuffer == nullptr) {
        return false;
    }

    tinfl_decompressor* decompressor =
        (tinfl_decompressor*)malloc(sizeof(tinfl_decompressor));

    if (decompressor == nullptr) {
        free(outputBuffer);
        return false;
    }

    memset(decompressor, 0, sizeof(tinfl_decompressor));

    size_t inputSize = deflateLength;
    size_t outputSize = 512;

    tinfl_status status =
        tinfl_decompress(
            decompressor,
            gzipData + deflateStart,
            &inputSize,
            outputBuffer,
            outputBuffer,
            &outputSize,
            TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF
        );

    free(decompressor);

    if (status != TINFL_STATUS_DONE) {
        free(outputBuffer);
        return false;
    }

    output = "";

    for (size_t i = 0; i < outputSize; i++) {
        output += (char)outputBuffer[i];
    }

    free(outputBuffer);

    return true;
}

bool testValloxIP(const IPAddress& ip, String& responseInfo)
{
    WiFiClient client;

    client.setTimeout(1000);

    Serial.print("Prüfe ");
    Serial.print(ip);
    Serial.print(" ... ");

    if (!client.connect(ip, 80, 500)) {

        Serial.println("kein Port 80");

        responseInfo = "kein Port 80";
        return false;
    }

    client.print(
        "GET /js/config.js HTTP/1.0\r\n"
        "Host: " + ip.toString() + "\r\n"
        "Accept-Encoding: identity\r\n"
        "\r\n"
    );

    Serial.println("HTTP-Request gesendet.");

    unsigned long start = millis();

    while (!client.available() && millis() - start < 3000) {
        delay(10);
    }

    if (!client.available()) {

        Serial.println("Keine HTTP-Daten erhalten.");

        client.stop();

        responseInfo = "keine HTTP-Antwort";
        return false;
    }

    String response;

    while (client.available()) {

        char c = client.read();
        response += c;

        if (response.length() >= 4096) {
            break;
        }
    }

    client.stop();

    int headerEnd = response.indexOf("\r\n\r\n");

    if (headerEnd >= 0) {

        int bodyStart = headerEnd + 4;

        int bodyLength = response.length() - bodyStart;

        Serial.print("HTTP-Header-Länge: ");
        Serial.println(bodyStart);

        Serial.print("GZIP-Body-Länge: ");
        Serial.println(bodyLength);

        Serial.print("GZIP-Body Anfang HEX: ");

        for (int i = 0; i < min(16, bodyLength); i++) {

            uint8_t b = (uint8_t)response[bodyStart + i];

            if (b < 16) Serial.print("0");

            Serial.print(b, HEX);
            Serial.print(" ");
        }

        Serial.println();

    } else {

        Serial.println("Kein Ende des HTTP-Headers gefunden.");
    }

    Serial.println();

    Serial.print("HTTP-Antwort erhalten: ");
    Serial.print(response.length());
    Serial.println(" Bytes");

/*
    Serial.println("----- Antwort Anfang -----");
    Serial.println(response.substring(0, min((int)response.length(), 1000)));
    Serial.println("----- Antwort Ende -----");
*/

    if (headerEnd >= 0) {

        int bodyStart = headerEnd + 4;

        size_t bodyLength =
            response.length() - bodyStart;

        String decompressed;

        if (decompressGzip(
                (const uint8_t*)response.c_str() + bodyStart,
                bodyLength,
                decompressed)) {

            Serial.print("GZIP erfolgreich dekomprimiert. ");
            Serial.print("Unkomprimierte Länge: ");
            Serial.println(decompressed.length());

            Serial.println("----- Dekomprimierte Antwort -----");
            Serial.println(decompressed);
            Serial.println("----- Ende -----");

            String decompressedLower = decompressed;
            decompressedLower.toLowerCase();

            if (decompressedLower.indexOf("brand") >= 0 &&
                decompressedLower.indexOf("vallox") >= 0) {

                responseInfo = "Vallox gefunden";

                Serial.println("-> V A L L O X");

                return true;
            }

        } else {

            Serial.println("GZIP-Dekompression fehlgeschlagen.");
        }
    }
    responseInfo = "kein Vallox";
    Serial.println("-> keine Vallox-Kennung");

    return false;
}


// ============================================================
// Vallox-Netzwerksuche
// ============================================================

void handleValloxScan()
{
    valloxScanActive = true;
    valloxScanCurrent = valloxScanStart;
    valloxScanFoundIP = IPAddress(0, 0, 0, 0);
    valloxScanStatus = "Suche gestartet";

    String html =
        pageHeader("Vallox BOOST – Suche");

    html += "<div class='card'>";
    html += "<h1>Vallox wird gesucht ...</h1>";

    html += "<p>";
    html += "Netzwerk: ";
    html += WiFi.localIP()[0];
    html += ".";
    html += WiFi.localIP()[1];
    html += ".";
    html += WiFi.localIP()[2];
    html += ".0/24";
    html += "</p>";

    html += "<p>";
    html += "Aktuell geprüft:<br>";
    html += "<strong id='scan-ip'>-</strong>";
    html += "</p>";

    html += "<p>";
    html += "<strong id='scan-progress'>0 / 254</strong>";
    html += "</p>";

    html += "<p id='scan-status' class='small'>";
    html += "Suche wird gestartet ...";
    html += "</p>";

    html += "<p>";
    html += "<a class='button secondary' href='/vallox'>Zurück</a>";
    html += "</p>";

    html += "</div>";

    html += "<script>";
    html += "function scanStep() {";
    html += "fetch('/vallox-scan-step')";
    html += ".then(r => r.json())";
    html += ".then(d => {";

    html += "document.getElementById('scan-ip').textContent = d.ip;";
    html += "document.getElementById('scan-progress').textContent = d.current + ' / ' + d.total;";
    html += "document.getElementById('scan-status').textContent = d.status;";

    html += "if (d.done) {";
    html += "if (d.found) {";
    html += "document.getElementById('scan-status').innerHTML = '<strong>Vallox gefunden!</strong><br>IP-Adresse: ' + d.ip + '<br><span class=\"small\">IP-Adresse wurde gespeichert.</span><br><br><a class=\"button\" href=\"/vallox\">Zur Vallox-Konfiguration</a>';";
    html += "} else {";
    html += "document.getElementById('scan-status').innerHTML = 'Kein Vallox-Gerät gefunden.<br><br><a class=\"button\" href=\"/vallox\">Zurück</a>';";
    html += "}";
    html += "} else {";
    html += "setTimeout(scanStep, 300);";
    html += "}";
    html += "})";
    html += ".catch(e => {";
    html += "document.getElementById('scan-status').textContent = 'Fehler bei der Suche.';";
    html += "});";
    html += "}";
    html += "scanStep();";
    html += "</script>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


void handleValloxScanStep()
{
    if (!valloxScanActive) {

        server.send(
            200,
            "application/json",
            "{\"done\":true,\"found\":false,\"ip\":\"-\",\"current\":0,\"total\":254,\"status\":\"Kein aktiver Scan.\"}"
        );
        return;
    }

    int host = valloxScanCurrent;

    IPAddress ip(
        WiFi.localIP()[0],
        WiFi.localIP()[1],
        WiFi.localIP()[2],
        host
    );

    // --------------------------------------------------------
    // Phase 1: schneller TCP-Port-80-Test
    // --------------------------------------------------------
    // Nur wenn Port 80 offen ist, machen wir den deutlich
    // langsameren HTTP-Test auf /js/config.js.
    bool port80Open = checkValloxPort80(ip);
    bool found = false;
    String status;
    unsigned long now = millis();

    if (port80Open) {

        Serial.print("[");
        Serial.print(now / 1000);
        Serial.print(".");
        if ((now % 1000) < 100) Serial.print("0");
        if ((now % 1000) < 10)  Serial.print("0");
        Serial.print(now % 1000);
        Serial.print("] Prüfe ");
        Serial.print(ip);
        Serial.print(" ... ");
        Serial.println(" ... Port 80 offen -> HTTP/Vallox-Test");

        String responseInfo;
        found = testValloxIP(ip, responseInfo);
        status = responseInfo;

    } else {

        Serial.print("[");
        Serial.print(now / 1000);
        Serial.print(".");
        if ((now % 1000) < 100) Serial.print("0");
        if ((now % 1000) < 10)  Serial.print("0");
        Serial.print(now % 1000);
        Serial.print("] Prüfe ");
        Serial.print(ip);
        Serial.print(" ... ");
        Serial.println(" ... kein Port 80");

        status = "kein Port 80";
    }

    valloxScanCurrent++;

    if (found) {

        valloxScanActive = false;
        valloxScanFoundIP = ip;
        valloxScanStatus = "Vallox gefunden";

        // Treffer direkt als Vallox-IP übernehmen.
        saveValloxIP(ip.toString());

        String json = "{";
        json += "\"done\":true,";
        json += "\"found\":true,";
        json += "\"ip\":\"" + ip.toString() + "\",";
        json += "\"current\":" + String(host) + ",";
        json += "\"total\":254,";
        json += "\"status\":\"Vallox gefunden und gespeichert\"";
        json += "}";

        server.send(200, "application/json", json);
        return;
    }

    if (valloxScanCurrent > valloxScanEnd ) {

        valloxScanActive = false;

        String json = "{";
        json += "\"done\":true,";
        json += "\"found\":false,";
        json += "\"ip\":\"-\",";
        json += "\"current\":254,";
        json += "\"total\":254,";
        json += "\"status\":\"Kein Vallox-Gerät gefunden.\"";
        json += "}";

        server.send(200, "application/json", json);
        return;
    }

    String json = "{";
    json += "\"done\":false,";
    json += "\"found\":false,";
    json += "\"ip\":\"" + ip.toString() + "\",";
    json += "\"current\":" + String(host) + ",";
    json += "\"total\":254,";
    json += "\"status\":\"" + status + "\"";
    json += "}";

    server.send(200, "application/json", json);
}


// ============================================================
// Webserver: Status
// ============================================================

void handleStatus()
{
    cleanupHumidityHistory();

    float average = getHumidityAverage();
    float nextLimit = NAN;
    const char* nextLimitLabel = "";

    if (boostState == BOOST_RECOVERY && boostRestartLocked) {

        nextLimit = floor(
            boostReferenceHumidity + boostConfig.offThreshold
        );
        nextLimitLabel = "Sperre lösen bei";

    } else if (!isnan(average)) {

        if (boostState == BOOST_NORMAL) {

            nextLimit =
                ceil(
                    average +
                    boostConfig.onThreshold
                );

            nextLimitLabel = "BOOST-Einschaltgrenze";

        } else if (boostState == BOOST_ACTIVE) {

            nextLimit =
                floor(
                    boostReferenceHumidity +
                    boostConfig.offThreshold
                );

            nextLimitLabel = "BOOST-Ausschaltgrenze";

        } else if (boostState == BOOST_RECOVERY) {

            nextLimit =
                ceil(
                    boostReferenceHumidity +
                    boostConfig.onThreshold
                );

            nextLimitLabel = "BOOST-Einschaltgrenze";
        }
    }

    String json = "{";

    json += "\"humidity\":";
    if (isnan(currentHumidity)) {
        json += "null";
    } else {
        json += String(currentHumidity, 1);
    }

    json += ",\"average\":";
    if (isnan(average)) {
        json += "null";
    } else {
        json += String(average, 1);
    }

    json += ",\"historyMinutes\":";
    json += String(getHistoryDurationMinutes(), 1);

    json += ",\"historySamples\":";
    json += String(humidityHistoryCount);

    json += ",\"state\":\"";
    json += boostStateName(boostState);
    json += "\"";

    json += ",\"boostRestartLocked\":";
    json += boostRestartLocked ? "true" : "false";

    json += ",\"valloxProfile\":\"";
    json += valloxProfileName(currentValloxProfile);
    json += "\"";

    json += ",\"previousProfile\":\"";
    json += valloxProfileName(previousValloxProfile);
    json += "\"";

    json += ",\"reference\":";
    if (isnan(boostReferenceHumidity)) {
        json += "null";
    } else {
        json += String(boostReferenceHumidity, 1);
    }

    json += ",\"nextLimit\":";
    if (isnan(nextLimit)) {
        json += "null";
    } else {
        json += String(nextLimit, 0);
    }

    json += ",\"nextLimitLabel\":\"";
    json += nextLimitLabel;
    json += "\"";

    json += ",\"onThreshold\":";
    json += String(boostConfig.onThreshold, 1);

    json += ",\"offThreshold\":";
    json += String(boostConfig.offThreshold, 1);

    json += ",\"intervalSeconds\":";
    json += String(boostConfig.intervalSeconds);

    json += ",\"configuredHistoryMinutes\":";
    json += String(boostConfig.historyMinutes);

    json += ",\"systemTime\":\"";
    json += getSystemTimeString();
    json += "\"";

    json += ",\"lastRestart\":\"";
    if (lastRestartEpoch != 0) {
        json += formatRestartTimestamp(lastRestartEpoch, true);
        json += " (";
        json += lastRestartReason;
        json += ")";
    } else {
        json += "-";
    }
    json += "\"";

    json += ",\"nextPlannedRestart\":\"";
    json += getNextPlannedRestartString();
    json += "\"";

    json += "}";

    server.send(
        200,
        "application/json",
        json
    );
}


// ============================================================
// Webserver: 24-Stunden-Verlauf
// ============================================================

void handleGraphData()
{
    processGraphHistory();

    uint64_t epoch = 0;
    getCurrentSystemEpoch(epoch);

    String json;
    json.reserve(32 + graphHistoryCount * 48);

    json += "{";
    json += "\"now\":";
    json += String((uint32_t)epoch);
    json += ",\"points\":[";

    for (int i = 0; i < graphHistoryCount; i++) {

        int index =
            (graphHistoryStart + i) %
            GRAPH_HISTORY_MAX_POINTS;

        const GraphPoint& point = graphHistory[index];

        if (i > 0) {
            json += ",";
        }

        json += "{\"t\":";
        json += String(point.timestamp);
        json += ",\"h\":";
        json += String(point.humidity, 1);
        json += ",\"f\":";
        if (isnan(point.fanSpeed)) {
            json += "null";
        } else {
            json += String(point.fanSpeed, 1);
        }
        json += "}";
    }

    json += "]}";

    server.send(
        200,
        "application/json",
        json
    );
}


void handleGraph()
{
    if (setupMode) {

        server.sendHeader("Location", "/setup");
        server.send(302, "text/plain", "Weiterleitung");
        return;
    }

    String html = pageHeader("Vallox BOOST – Verlauf", true);

    html += "<div class='card'>";
    html += "<h1>Tagesverlauf</h1>";
    html += "<p class='small'>Relative Luftfeuchtigkeit und Lüfterleistung. ";
    html += "Angezeigt werden die heute aufgezeichneten Minutenmittelwerte.</p>";

    html += "<p style='font-size:.9rem;margin-bottom:8px;'>";
    html += "<span style='color:#e58a18;font-weight:bold;'>&#9632; Lüfterleistung (%)</span>";
    html += "&nbsp;&nbsp;";
    html += "<span style='color:#1976d2;font-weight:bold;'>&#9632; Feuchtigkeit (% rF)</span>";
    html += "</p>";

    html += "<div id='graph-wrap' style='position:relative;width:100%;'>";
    html += "<canvas id='graph' style='display:block;width:100%;height:320px;touch-action:pan-y;'></canvas>";
    html += "<div id='graph-tooltip' style='display:none;position:absolute;z-index:2;padding:7px 10px;background:#20242b;color:#fff;border-radius:6px;font-size:12px;line-height:1.5;white-space:nowrap;pointer-events:none;box-shadow:0 2px 8px rgba(0,0,0,.25);'></div>";
    html += "</div>";

    html += "<p class='small'>Datenpunkt mit Maus oder Finger berühren, um Uhrzeit und Werte anzuzeigen.</p>";
    html += "<p id='graph-info' class='small'>Verlauf wird geladen ...</p>";
    html += "<p id='graph-error' class='error' style='display:none'>Verlaufsdaten momentan nicht erreichbar.</p>";

    html += "<a class='button secondary' href='/'>Zurück</a>";
    html += "</div>";

    html += "<script>";
    html += "const canvas=document.getElementById('graph');";
    html += "const ctx=canvas.getContext('2d');";
    html += "let graphData=null;";
    html += "let selectedGraphPoint=-1;";
    html += "const tooltip=document.getElementById('graph-tooltip');";
    html += "const graphLeft=48,graphRight=48,graphTop=12,graphBottom=32;";

    html += "function getGraphTimeRange(){";
    html += "const current=new Date(graphData.now*1000);";
    html += "const dayStart=new Date(current);dayStart.setHours(0,0,0,0);";
    html += "const hour=current.getHours();";
    html += "const axisEndHour=hour<6?6:hour<12?12:hour<18?18:24;";
    html += "const dayEnd=new Date(dayStart);dayEnd.setHours(axisEndHour,0,0,0);";
    html += "return {start:dayStart.getTime()/1000,end:dayEnd.getTime()/1000,axisEndHour:axisEndHour,dayStart:dayStart};";
    html += "}";
    html += "function drawGraph(){";
    html += "if(!graphData)return;";
    html += "const w=canvas.clientWidth;";
    html += "const h=320;";
    html += "const ratio=window.devicePixelRatio||1;";
    html += "canvas.width=Math.max(1,Math.floor(w*ratio));";
    html += "canvas.height=Math.floor(h*ratio);";
    html += "ctx.setTransform(ratio,0,0,ratio,0,0);";
    html += "ctx.clearRect(0,0,w,h);";

    html += "const left=graphLeft,right=graphRight,top=graphTop,bottom=graphBottom;";
    html += "const plotW=w-left-right,plotH=h-top-bottom;";
    html += "const now=graphData.now;";
    html += "const range=getGraphTimeRange();";
    html += "const start=range.start,end=range.end;";
    html += "const x=t=>left+((t-start)/(end-start))*plotW;";
    html += "let rhMin=";
    html += GRAPH_RH_DEFAULT_MIN;
    html += ",rhMax=";
    html += GRAPH_RH_DEFAULT_MAX;
    html += ";";
    html += "for(const p of graphData.points){";
    html += "if(p.t<start||p.t>now)continue;";
    html += "rhMin=Math.min(rhMin,Math.floor(p.h/10)*10);";
    html += "rhMax=Math.max(rhMax,Math.ceil(p.h/10)*10);";
    html += "}";
    html += "const yFan=v=>top+plotH-(v/100)*plotH;";
    html += "const yRh=v=>top+plotH-((v-rhMin)/(rhMax-rhMin))*plotH;";

    html += "ctx.font='11px Arial';";
    html += "ctx.textBaseline='middle';";
    html += "ctx.lineWidth=1;";
    html += "ctx.strokeStyle='#e2e5e9';";
    html += "for(let v=0;v<=100;v+=20){";
    html += "const yy=yFan(v);";
    html += "ctx.beginPath();ctx.moveTo(left,yy);ctx.lineTo(w-right,yy);ctx.stroke();";
    html += "ctx.textAlign='right';ctx.fillStyle='#e58a18';";
    html += "ctx.fillText(v+'%',left-7,yy);";
    html += "}";
    html += "ctx.textAlign='left';ctx.fillStyle='#1976d2';";
    html += "for(let v=rhMin;v<=rhMax;v+=10){";
    html += "ctx.fillText(v+'%',w-right+7,yRh(v));";
    html += "}";
    html += "ctx.strokeStyle='#e58a18';ctx.beginPath();ctx.moveTo(left,top);ctx.lineTo(left,top+plotH);ctx.stroke();";
    html += "ctx.strokeStyle='#1976d2';ctx.beginPath();ctx.moveTo(w-right,top);ctx.lineTo(w-right,top+plotH);ctx.stroke();";

    html += "ctx.textAlign='center';ctx.textBaseline='top';ctx.fillStyle='#666';";
    html += "for(let hours=0;hours<=range.axisEndHour;hours+=";
    html += GRAPH_X_AXIS_LABEL_INTERVAL_HOURS;
    html += "){";
    html += "const tickDate=new Date(range.dayStart);tickDate.setHours(hours,0,0,0);";
    html += "const t=tickDate.getTime()/1000;";
    html += "const xx=x(t);";
    html += "const label=hours===24?'24:00':String(hours).padStart(2,'0')+':00';";
    html += "ctx.fillText(label,xx,h-bottom+8);";
    html += "}";

    html += "function drawLine(key,color,yValue){";
    html += "const pts=graphData.points;";
    html += "ctx.strokeStyle=color;ctx.lineWidth=2;ctx.lineJoin='round';ctx.lineCap='round';";
    html += "ctx.beginPath();let started=false;";
    html += "for(let i=0;i<pts.length;i++){";
    html += "const p=pts[i];";
    html += "if(p.t<start||p.t>now)continue;";
    html += "const value=p[key];if(!Number.isFinite(value))continue;";
    html += "const xx=x(p.t),yy=yValue(value);";
    html += "if(!started){ctx.moveTo(xx,yy);started=true;}else{ctx.lineTo(xx,yy);}";
    html += "}";
    html += "if(started)ctx.stroke();";
    html += "for(let i=0;i<pts.length;i++){";
    html += "const p=pts[i];if(p.t<start||p.t>now)continue;";
    html += "if(!Number.isFinite(p[key]))continue;";
    html += "ctx.fillStyle=color;ctx.beginPath();ctx.arc(x(p.t),yValue(p[key]),2,0,Math.PI*2);ctx.fill();";
    html += "}";
    html += "}";
    html += "drawLine('f','#e58a18',yFan);";
    html += "drawLine('h','#1976d2',yRh);";

    html += "if(selectedGraphPoint>=0&&selectedGraphPoint<graphData.points.length){";
    html += "const p=graphData.points[selectedGraphPoint],xx=x(p.t);";
    html += "ctx.save();ctx.strokeStyle='#555';ctx.setLineDash([4,3]);ctx.lineWidth=1;";
    html += "ctx.beginPath();ctx.moveTo(xx,top);ctx.lineTo(xx,top+plotH);ctx.stroke();ctx.restore();";
    html += "if(Number.isFinite(p.f)){ctx.fillStyle='#e58a18';ctx.beginPath();ctx.arc(xx,yFan(p.f),4,0,Math.PI*2);ctx.fill();}";
    html += "ctx.fillStyle='#1976d2';ctx.beginPath();ctx.arc(xx,yRh(p.h),4,0,Math.PI*2);ctx.fill();";
    html += "}";

    html += "if(!graphData.points.some(p=>p.t>=start&&p.t<=now)){";
    html += "ctx.fillStyle='#666';ctx.textAlign='center';ctx.textBaseline='middle';";
    html += "ctx.fillText('Noch keine Messwerte heute',left+plotW/2,top+plotH/2);";
    html += "}";
    html += "}";

    html += "function showGraphTooltip(event){";
    html += "if(!graphData||graphData.points.length===0)return;";
    html += "const rect=canvas.getBoundingClientRect();";
    html += "const px=event.clientX-rect.left;";
    html += "const plotW=rect.width-graphLeft-graphRight;";
    html += "if(px<graphLeft||px>rect.width-graphRight){tooltip.style.display='none';return;}";
    html += "const now=graphData.now,range=getGraphTimeRange();";
    html += "const start=range.start,end=range.end;";
    html += "const targetTime=start+((px-graphLeft)/plotW)*(end-start);";
    html += "let best=-1,bestDistance=Infinity;";
    html += "for(let i=0;i<graphData.points.length;i++){";
    html += "const p=graphData.points[i];if(p.t<start||p.t>now)continue;";
    html += "const distance=Math.abs(p.t-targetTime);";
    html += "if(distance<bestDistance){bestDistance=distance;best=i;}";
    html += "}";
    html += "if(best<0||bestDistance>1800){tooltip.style.display='none';selectedGraphPoint=-1;drawGraph();return;}";
    html += "selectedGraphPoint=best;const p=graphData.points[best];";
    html += "const d=new Date(p.t*1000);";
    html += "const time=String(d.getHours()).padStart(2,'0')+':'+String(d.getMinutes()).padStart(2,'0');";
    html += "const date=String(d.getDate()).padStart(2,'0')+'.'+String(d.getMonth()+1).padStart(2,'0')+'.'+d.getFullYear();";
    html += "const fanText=Number.isFinite(p.f)?p.f.toFixed(0)+' %':'--';";
    html += "tooltip.textContent=date+' '+time+' | Lüfter: '+fanText+' | Feuchte: '+p.h.toFixed(1)+' % rF';";
    html += "tooltip.style.display='block';";
    html += "const tipWidth=tooltip.offsetWidth,tipHeight=tooltip.offsetHeight;";
    html += "let tipX=px+12;if(tipX+tipWidth>rect.width)tipX=px-tipWidth-12;";
    html += "let tipY=event.clientY-rect.top-tipHeight-10;if(tipY<0)tipY=event.clientY-rect.top+12;";
    html += "tooltip.style.left=Math.max(0,tipX)+'px';tooltip.style.top=Math.max(0,tipY)+'px';";
    html += "drawGraph();";
    html += "}";
    html += "canvas.addEventListener('pointermove',showGraphTooltip);";
    html += "canvas.addEventListener('pointerdown',showGraphTooltip);";
    html += "canvas.addEventListener('pointerleave',()=>{selectedGraphPoint=-1;tooltip.style.display='none';drawGraph();});";

    html += "function refreshGraph(){";
    html += "fetch('/graph-data').then(r=>{if(!r.ok)throw new Error('HTTP '+r.status);return r.json();}).then(d=>{";
    html += "graphData=d;selectedGraphPoint=-1;tooltip.style.display='none';";
    html += "try{drawGraph();}catch(e){console.error('Graph-Zeichenfehler:',e);const err=document.getElementById('graph-error');err.textContent='Fehler beim Zeichnen des Verlaufs: '+e.message;err.style.display='block';return;}";
    html += "const todayStart=getGraphTimeRange().start;";
    html += "const todayCount=d.points.filter(p=>p.t>=todayStart&&p.t<=d.now).length;";
    html += "document.getElementById('graph-info').textContent=todayCount+' Minutenwerte heute';";
    html += "document.getElementById('graph-error').style.display='none';";
    html += "}).catch(e=>{console.error('Fehler beim Laden der Verlaufsdaten:',e);const err=document.getElementById('graph-error');err.textContent='Verlaufsdaten nicht abrufbar: '+e.message;err.style.display='block';});";
    html += "}";

    html += "refreshGraph();";
    html += "setInterval(refreshGraph,30000);";
    html += "window.addEventListener('resize',drawGraph);";
    html += "</script>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Webserver: Hauptseite
// ============================================================

void handleRoot()
{
    if (setupMode) {

        server.sendHeader("Location", "/setup");

        server.send(302, "text/plain", "Weiterleitung");

        return;
    }

    String html = pageHeader("Vallox BOOST");

    html += "<div class='card'>";

    html += "<h1>Vallox BOOST</h1>";

    html += "<div class='status-grid'>";

    html += "<div><span>Aktuelle Feuchte</span>";
    html += "<strong id='humidity'>-</strong></div>";

    html += "<div><span id='next-limit-label'>BOOST-Grenze</span>";
    html += "<strong id='next-limit'>-</strong></div>";

    html += "<div><span>Status</span>";
    html += "<strong id='state'>-</strong></div>";

    html += "<div><span>Vallox-Modus</span>";
    html += "<strong id='vallox-profile'>-</strong></div>";

    html += "<div><span>Historie</span>";
    html += "<strong id='history'>-</strong></div>";

    html += "</div>";

    html += "<p class='small'>";
    html += "Aktuelle Systemzeit: <span id='system-time'>-</span><br>";
    html += "Letzter Restart: <span id='last-restart'>-</span><br>";
    html += "Nächster planmäßiger Restart: <span id='next-restart'>-</span>";
    html += "</p>";

    html += "<p id='boost-lock-status' class='small' style='display:none; color:#b96819; font-weight:bold;'>";
    html += "BOOST manuell beendet – Wiedereinschalten gesperrt.";
    html += "</p>";

    html += "<p id='status-error' class='error' style='display:none'>";
    html += "Status momentan nicht erreichbar.";
    html += "</p>";

    html += "<a class='button' href='/details'>Details</a>";
    html += " &nbsp; ";
    html += "<a class='button' href='/history'>Grafik</a>";

    html += "</div>";

    html += "<div class='card'>";
    html += "<h2>Vallox-Control</h2>";
    html += "<p>";
    html += "Diese Buttons senden direkt ein Vallox-Profil."; 
    html += "</p>";
    html += "<form action='/test-boost' method='POST' style='display:inline-block; margin-right:8px;'>";
    html += "<button type='submit'>BOOST senden</button>";
    html += "</form>";
    html += "<form action='/test-home' method='POST' style='display:inline-block;'>";
    html += "<button type='submit' class='button'>HOME senden</button>";
    html += "</form>";
    html += "<form action='/end-boost-now' method='POST' style='margin-top:12px;'>";
    html += "<button type='submit' style='width:100%; background:#d97706; color:#fff; border:0; font-weight:bold;'>";
    html += "&#9209; END BOOST NOW";
    html += "</button>";
    html += "</form>";
    html += "</div>";

    html += "<div class='card'>";
    html += "<a class='button secondary' href='/config'>App-Konfiguration</a>";
    html += "</div>";


    html += "<script>";
    html += "function refreshStatus(){";
    html += "fetch('/status')";
    html += ".then(r=>r.json())";
    html += ".then(d=>{";

    html += "document.getElementById('humidity').textContent = d.humidity === null ? '-' : Math.round(d.humidity) + ' %';";
    html += "document.getElementById('next-limit-label').textContent = d.nextLimitLabel || 'BOOST-Grenze';";
    html += "document.getElementById('next-limit').textContent = d.nextLimit === null ? '-' : Math.round(d.nextLimit) + ' %';";
    html += "document.getElementById('state').textContent = d.state;";
    html += "document.getElementById('boost-lock-status').style.display = d.boostRestartLocked ? 'block' : 'none';";
    html += "document.getElementById('vallox-profile').textContent = d.valloxProfile;";
    html += "document.getElementById('history').textContent = d.historyMinutes.toFixed(1) + ' min / ' + d.historySamples + ' Werte';";
    html += "document.getElementById('system-time').textContent = d.systemTime || '-';";
    html += "document.getElementById('last-restart').textContent = d.lastRestart || '-';";
    html += "document.getElementById('next-restart').textContent = d.nextPlannedRestart || '-';";
    html += "document.getElementById('status-error').style.display='none';";

    html += "})";
    html += ".catch(()=>{";
    html += "document.getElementById('status-error').style.display='block';";
    html += "});";    html += "}";

    html += "refreshStatus();";
    html += "setInterval(refreshStatus,2000);";
    html += "</script>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Webserver: Vallox-Schreibtest
// ============================================================

void handleValloxBoostTest()
{
    bool success = setValloxProfile(VALLOX_PROFILE_BOOST);

    if (success) {
        Serial.println("Vallox-BOOST-Test erfolgreich.");
    } else {
        Serial.println("Vallox-BOOST-Test fehlgeschlagen.");
    }

    server.sendHeader("Location", "/");
    server.send(303, "text/plain", "Zurück zur Hauptseite");
}


void handleEndBoostNow()
{
    if (boostState != BOOST_ACTIVE) {
        Serial.println("END BOOST NOW: Kein automatischer BOOST aktiv; keine Aktion.");
        server.sendHeader("Location", "/");
        server.send(303, "text/plain", "Kein aktiver BOOST");
        return;
    }

    ValloxProfile restoreProfile = previousValloxProfile;
    if (restoreProfile == VALLOX_PROFILE_BOOST ||
        restoreProfile == VALLOX_PROFILE_UNKNOWN) {
        restoreProfile = VALLOX_PROFILE_HOME;
    }

    Serial.println();
    Serial.println("=== END BOOST NOW ===");
    Serial.print("Stelle ursprüngliches Profil wieder her: ");
    Serial.println(valloxProfileName(restoreProfile));

    if (setValloxProfile(restoreProfile, previousValloxProfileTimer)) {
        currentValloxProfile = restoreProfile;
        boostState = BOOST_RECOVERY;
        recoveryStartedAt = millis();
        boostRestartLocked = true;

        Serial.println("BOOST manuell beendet.");
        Serial.println("Wiedereinschalten bis zur ursprünglichen Ausschaltschwelle gesperrt.");
        Serial.print("Ursprüngliche Referenz: ");
        Serial.print(boostReferenceHumidity, 1);
        Serial.println(" % rF");
        Serial.print("Sperre wird bei höchstens ");
        Serial.print(floor(boostReferenceHumidity + boostConfig.offThreshold), 0);
        Serial.println(" % rF aufgehoben.");
    } else {
        Serial.println("FEHLER: Vallox-Profilwechsel nicht bestätigt. BOOST-Zustand bleibt unverändert.");
    }

    server.sendHeader("Location", "/");
    server.send(303, "text/plain", "Zurück zur Hauptseite");
}


void handleValloxHomeTest()
{
    bool success = setValloxProfile(VALLOX_PROFILE_HOME);

    if (success) {
        Serial.println("Vallox-HOME-Test erfolgreich.");
    } else {
        Serial.println("Vallox-HOME-Test fehlgeschlagen.");
    }

    server.sendHeader("Location", "/");
    server.send(303, "text/plain", "Zurück zur Hauptseite");
}


// ============================================================
// Webserver: App-Konfiguration
// ============================================================

void handleConfig()
{
    if (setupMode) {

        server.sendHeader("Location", "/setup");

        server.send(302, "text/plain", "Weiterleitung");

        return;
    }

    String valloxIP = getStoredValloxIP();

    String html = pageHeader("Vallox BOOST – App-Konfiguration");

    html += "<div class='card'>";

    html += "<h1>App-Konfiguration</h1>";

    html += "<p>";
    html += "Hier können WLAN, BOOST und die Vallox-Anlage konfiguriert werden.";
    html += "</p>";

    html += "</div>";

    // --------------------------------------------------------
    // WLAN
    // --------------------------------------------------------

    html += "<div class='card'>";

    html += "<h2>WLAN</h2>";

    html += "<p>";
    html += "<b>SSID:</b> ";
    html += htmlEscape(WiFi.SSID());
    html += "<br>";

    html += "<b>IP:</b> ";
    html += WiFi.localIP().toString();
    html += "<br>";

    html += "<b>Signal:</b> ";
    html += String(WiFi.RSSI());
    html += " dBm";
    html += "</p>";

    html += "<a class='button' href='/setup'>";
    html += "WLAN konfigurieren";
    html += "</a>";

    html += "</div>";

    // --------------------------------------------------------
    // BOOST
    // --------------------------------------------------------

    html += "<div class='card'>";

    html += "<h2>BOOST</h2>";

    html += "<p>";
    html += "Einschalten bei +";
    html += String(boostConfig.onThreshold, 1);
    html += " % rF,<br>";
    html += "ausschalten bei +";
    html += String(boostConfig.offThreshold, 1);
    html += " % rF.<br>";
    html += "Messintervall: ";
    html += String(boostConfig.intervalSeconds);
    html += " s<br>";
    html += "Vergleichshistorie: ";
    html += String(boostConfig.historyMinutes);
    html += " min";
    html += "</p>";

    html += "<a class='button' href='/boost'>";
    html += "BOOST konfigurieren";
    html += "</a>";

    html += "</div>";

    // --------------------------------------------------------
    // Vallox
    // --------------------------------------------------------

    html += "<div class='card'>";

    html += "<h2>Vallox-Anlage</h2>";

    if (valloxIP.isEmpty()) {

        html += "<p>";
        html += "Noch keine Vallox-Anlage konfiguriert.";
        html += "</p>";

    } else {

        html += "<p>";
        html += "<b>IP-Adresse:</b><br>";
        html += "<span class='ip'>";
        html += htmlEscape(valloxIP);
        html += "</span>";
        html += "</p>";
    }

    html += "<a class='button' href='/vallox'>";
    html += "Vallox konfigurieren";
    html += "</a>";

    html += "</div>";

    html += "<a class='button secondary' href='/'>Zurück zur Hauptseite</a>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Webserver: Details
// ============================================================

void handleDetails()
{
    if (setupMode) {

        server.sendHeader("Location", "/setup");

        server.send(302, "text/plain", "Weiterleitung");

        return;
    }

    String html = pageHeader("Vallox BOOST – Details");

    html += "<div class='card'>";

    html += "<h1>Details</h1>";

    html += "<h2>BOOST-Status</h2>";

    html += "<div class='detail-grid'>";

    html += "<div><span>Status</span><strong id='d-state'>-</strong></div>";
    html += "<div><span>Vallox-Modus</span><strong id='d-vallox-profile'>-</strong></div>";
    html += "<div><span>Vorheriger Modus</span><strong id='d-previous-profile'>-</strong></div>";
    html += "<a class='button' href='/history'>Grafik</a>";

    html += "</div>";

    
    html += "<h2>Feuchte</h2>";

    html += "<div class='detail-grid'>";

    html += "<div><span>Aktuell</span><strong id='d-humidity'>-</strong></div>";
    html += "<div><span>Referenz</span><strong id='d-reference'>-</strong></div>";
    html += "<div><span>Durchschnitt</span><strong id='d-average'>-</strong></div>";
    html += "<div><span>Nächste BOOST-Grenze</span><strong id='d-next-limit'>-</strong></div>";

    html += "</div>";

    html += "<h2>Konfiguration</h2>";

    html += "<div class='detail-grid'>";

    html += "<div><span>Einschaltschwelle</span><strong id='d-on-threshold'>-</strong></div>";
    html += "<div><span>Ausschaltschwelle</span><strong id='d-off-threshold'>-</strong></div>";
    html += "<div><span>Messintervall</span><strong id='d-interval'>-</strong></div>";
    html += "<div><span>Vergleichshistorie</span><strong id='d-config-history'>-</strong></div>";

    html += "</div>";

    html += "<h2>Historie</h2>";

    html += "<div class='detail-grid'>";

    html += "<div><span>Aktuelle Länge</span><strong id='d-history'>-</strong></div>";
    html += "<div><span>Messwerte</span><strong id='d-samples'>-</strong></div>";

    html += "</div>";

    html += "<p id='details-error' class='error' style='display:none'>";
    html += "Status momentan nicht erreichbar.";
    html += "</p>";

    html += "<a class='button secondary' href='/'>Zurück</a>";

    html += "</div>";

    html += "<script>";
    html += "function refreshDetails(){";
    html += "fetch('/status')";
    html += ".then(r=>r.json())";
    html += ".then(d=>{";

    html += "document.getElementById('d-state').textContent=d.state;";
    html += "document.getElementById('d-vallox-profile').textContent=d.valloxProfile;";
    html += "document.getElementById('d-previous-profile').textContent=d.previousProfile;";
    html += "document.getElementById('d-humidity').textContent=d.humidity===null?'-':Math.round(d.humidity)+' %';";
    html += "document.getElementById('d-reference').textContent=d.reference===null?'-':d.reference.toFixed(1)+' % rF';";
    html += "document.getElementById('d-average').textContent=d.average===null?'-':d.average.toFixed(1)+' % rF';";
    html += "document.getElementById('d-next-limit').textContent=d.nextLimit===null?'-':Math.round(d.nextLimit)+' % rF';";
    html += "document.getElementById('d-on-threshold').textContent='+'+d.onThreshold.toFixed(1)+' % rF';";
    html += "document.getElementById('d-off-threshold').textContent='+'+d.offThreshold.toFixed(1)+' % rF';";
    html += "document.getElementById('d-interval').textContent=d.intervalSeconds+' s';";
    html += "document.getElementById('d-config-history').textContent=d.configuredHistoryMinutes+' min';";
    html += "document.getElementById('d-history').textContent=d.historyMinutes.toFixed(1)+' min';";
    html += "document.getElementById('d-samples').textContent=d.historySamples;";
    html += "document.getElementById('details-error').style.display='none';";

    html += "})";
    html += ".catch(()=>{";
    html += "document.getElementById('details-error').style.display='block';";
    html += "});";
    html += "}";

    html += "refreshDetails();";
    html += "setInterval(refreshDetails,2000);";
    html += "</script>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Webserver: WLAN Setup
// ============================================================

void handleSetup()
{
    int networkCount = WiFi.scanNetworks();

    String html = pageHeader("Vallox BOOST – WLAN Setup");

    html += "<div class='card'>";

    html += "<h1>WLAN einrichten</h1>";

    html += "<form action='/save' method='POST'>";

    html += "<label for='ssid'>";
    html += "<b>WLAN auswählen</b>";
    html += "</label>";

    html += "<select id='ssid' name='ssid'>";

    if (networkCount <= 0) {

        html += "<option value=''>";
        html += "Keine WLANs gefunden";
        html += "</option>";

    } else {

        for (int i = 0; i < networkCount; i++) {

            String ssid = WiFi.SSID(i);

            if (ssid.isEmpty()) {
                continue;
            }

            html += "<option value='";
            html += htmlEscape(ssid);
            html += "'>";

            html += htmlEscape(ssid);

            html += " (";            html += String(WiFi.RSSI(i));
            html += " dBm)";

            html += "</option>";
        }
    }

    html += "</select>";

    html += "<label for='password'>";
    html += "<b>WLAN-Passwort</b>";
    html += "</label>";

    html += "<input type='password' ";
    html += "id='password' ";
    html += "name='password' ";
    html += "autocomplete='current-password'>";

    html += "<button type='submit'>";
    html += "WLAN speichern";
    html += "</button>";

    html += " &nbsp; &nbsp; &nbsp; ";

    html += "<a class='button secondary' href='/config'>Abbrechen</a>";

    html += "</form>";

    html += "</div>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );

    WiFi.scanDelete();
}


// ============================================================
// Webserver: WLAN speichern
// ============================================================

void handleSave()
{
    String ssid = server.arg("ssid");
    String password = server.arg("password");

    if (ssid.isEmpty()) {

        String html = pageHeader("Fehler");

        html += "<div class='card'>";

        html += "<h1>Fehler</h1>";

        html += "<p class='error'>";
        html += "Es wurde kein WLAN ausgewählt.";
        html += "</p>";

        html += "<a class='button' href='/setup'>";
        html += "Zurück";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            400,
            "text/html; charset=utf-8",
            html
        );

        return;
    }


    saveConfig(ssid, password);

    Serial.println();
    Serial.println("Neue WLAN-Konfiguration gespeichert.");
    Serial.print("SSID: ");
    Serial.println(ssid);


    if (connectToWiFi()) {

        startMDNS();

        String targetUrl =
            "http://" + WiFi.localIP().toString() + "/";

        String mdnsUrl =
            "http://" + String(MDNS_HOSTNAME) + ".local/";


        String html =
            pageHeader("Vallox BOOST – WLAN verbunden");


        html += "<meta http-equiv='refresh' ";
        html += "content='5;url=";
        html += targetUrl;
        html += "'>";


        html += "<div class='card'>";

        html += "<h1>WLAN erfolgreich eingerichtet</h1>";

        html += "<p class='success'>";
        html += "<b>Der ESP ist jetzt mit dem Heim-WLAN verbunden.</b>";
        html += "</p>";

        html += "<p>";
        html += "Die neue IP-Adresse lautet:";
        html += "</p>";

        html += "<p class='ip'>";
        html += WiFi.localIP().toString();
        html += "</p>";

        html += "<p>";
        html += "Du wirst in wenigen Sekunden automatisch weitergeleitet.";
        html += "</p>";

        html += "<p>";

        html += "<a class='button' href='";
        html += targetUrl;
        html += "'>";
        html += "Vallox BOOST jetzt öffnen";
        html += "</a>";

        html += "</p>";

        html += "<p class='small'>";
        html += "mDNS-Adresse:";
        html += "<br>";
        html += "<a href='";
        html += mdnsUrl;
        html += "'>";
        html += htmlEscape(mdnsUrl);
        html += "</a>";
        html += "</p>";

        html += "</div>";

        html += pageFooter();


        /*
         * Antwort noch über 192.168.4.1 ausliefern.
         */
        server.send(
            200,
            "text/html; charset=utf-8",
            html
        );


        /*
         * Erst jetzt Setup-AP abschalten.
         */
        delay(1500);

        dnsServer.stop();

        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);

        setupMode = false;

        Serial.println();
        Serial.println("========================================");
        Serial.println("WLAN-Setup erfolgreich");
        Serial.println("========================================");

        Serial.print("ESP-IP: ");
        Serial.println(WiFi.localIP());

        Serial.print("mDNS: http://");
        Serial.print(MDNS_HOSTNAME);
        Serial.println(".local/");

        Serial.println("Setup-AP wurde abgeschaltet.");
        Serial.println();

    } else {

        String html =
            pageHeader("Vallox BOOST – Fehler");

        html += "<div class='card'>";

        html += "<h1>WLAN-Verbindung fehlgeschlagen</h1>";

        html += "<p class='error'>";
        html += "<b>Der ESP konnte sich nicht mit dem WLAN verbinden.</b>";
        html += "</p>";

        html += "<p>";
        html += "Bitte überprüfe WLAN-Name und Passwort.";
        html += "</p>";

        html += "<a class='button' href='/setup'>";
        html += "Erneut versuchen";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            200,
            "text/html; charset=utf-8",
            html
        );
    }
}


// ============================================================
// Webserver: BOOST-Konfiguration
// ============================================================

void handleBoost()
{
    String html =
        pageHeader("Vallox BOOST – Konfiguration");

    html += "<div class='card'>";

    html += "<h1>BOOST-Konfiguration</h1>";

    html += "<form action='/boost-save' method='POST'>";

    html += "<h2>Feuchtigkeit</h2>";

    html += "<label for='onThreshold'>";
    html += "<b>Einschaltschwelle</b><br> (% &uuml;ber dem Durchschnitt der Vergleichshistorie)";
    html += "</label>";

    html += "<input type='number' ";
    html += "id='onThreshold' ";
    html += "name='onThreshold' ";
    html += "min='1' max='15' step='0.1' ";
    html += "value='";
    html += String(boostConfig.onThreshold, 1);
    html += "'>";

    html += "<label for='offThreshold'>";
    html += "<b>Ausschaltschwelle</b><br> (% &uuml;ber der BOOST-ausl&ouml;senden Referenz)";
    html += "</label>";

    html += "<input type='number' ";
    html += "id='offThreshold' ";
    html += "name='offThreshold' ";
    html += "min='0' max='10' step='0.1' ";
    html += "value='";
    html += String(boostConfig.offThreshold, 1);
    html += "'>";

    html += "<h2>Messung</h2>";

    html += "<label for='intervalSeconds'>";
    html += "<b>Messintervall</b><br> (Zeitabstand in Sekunden)";
    html += "</label>";

    html += "<input type='number' ";
    html += "id='intervalSeconds' ";
    html += "name='intervalSeconds' ";
    html += "min='10' max='600' step='1' ";
    html += "value='";
    html += String(boostConfig.intervalSeconds);
    html += "'>";

    html += "<label for='historyMinutes'>";
    html += "<b>Vergleichshistorie</b><br> (L&auml;nge der Datenhistorie in Minuten)";
    html += "</label>";

    html += "<input type='number' ";
    html += "id='historyMinutes' ";
    html += "name='historyMinutes' ";
    html += "min='5' max='60' step='1' ";
    html += "value='";
    html += String(boostConfig.historyMinutes);
    html += "'>";

    html += "<button type='submit'>";
    html += "Einstellungen speichern";
    html += "</button>";

    html += "</form>";

    html += "</div>";
    html += "<div class='card'>";

    html += "<a class='button secondary' href='/config'>";
    html += "Zurück";
    html += "</a>";

    html += "</div>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


void handleBoostSave()
{
    float onThreshold =
        server.arg("onThreshold").toFloat();

    float offThreshold =
        server.arg("offThreshold").toFloat();

    unsigned long intervalSeconds =
        server.arg("intervalSeconds").toInt();

    unsigned long historyMinutes =
        server.arg("historyMinutes").toInt();

    if (onThreshold < 1.0 ||
        onThreshold > 15.0 ||
        offThreshold < 0.0 ||
        offThreshold > 10.0 ||
        intervalSeconds < 10 ||
        intervalSeconds > 600 ||
        historyMinutes < 5 ||
        historyMinutes > 60) {

        String html =
            pageHeader("Vallox BOOST – Fehler");

        html += "<div class='card'>";

        html += "<h1>Ungültige Einstellungen</h1>";

        html += "<p class='error'>";
        html += "Bitte überprüfe die eingegebenen Werte.";
        html += "</p>";

        html += "<a class='button' href='/boost'>";
        html += "Zurück";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            400,
            "text/html; charset=utf-8",
            html
        );

        return;
    }

    if (onThreshold <= offThreshold) {

        String html =
            pageHeader("Vallox BOOST – Fehler");

        html += "<div class='card'>";

        html += "<h1>Ungültige Einstellungen</h1>";

        html += "<p class='error'>";
        html += "Die Einschaltschwelle muss größer als ";
        html += "die Ausschaltschwelle sein.";
        html += "</p>";

        html += "<a class='button' href='/boost'>";
        html += "Zurück";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            400,
            "text/html; charset=utf-8",
            html
        );

        return;
    }

    boostConfig.onThreshold = onThreshold;
    boostConfig.offThreshold = offThreshold;
    boostConfig.intervalSeconds = intervalSeconds;
    boostConfig.historyMinutes = historyMinutes;

    saveBoostConfig();

    Serial.println();
    Serial.println("=== BOOST-Konfiguration gespeichert ===");

    Serial.print("Einschaltschwelle: +");
    Serial.print(boostConfig.onThreshold, 1);
    Serial.println(" %");

    Serial.print("Ausschaltschwelle: +");
    Serial.print(boostConfig.offThreshold, 1);
    Serial.println(" %");

    Serial.print("Messintervall: ");
    Serial.print(boostConfig.intervalSeconds);
    Serial.println(" Sekunden");

    Serial.print("Vergleichshistorie: ");
    Serial.print(boostConfig.historyMinutes);
    Serial.println(" Minuten");

    String html =
        pageHeader("Vallox BOOST – Konfiguration");

    html += "<div class='card'>";

    html += "<h1>Einstellungen gespeichert</h1>";

    html += "<p class='success'>";
    html += "<b>Die BOOST-Konfiguration wurde gespeichert.</b>";
    html += "</p>";

    html += "<a class='button' href='/boost'>";
    html += "Konfiguration anzeigen";
    html += "</a>";

    html += "</div>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Webserver: Vallox-Konfiguration
// ============================================================

void handleVallox()
{
    String valloxIP = getStoredValloxIP();

    String html =
        pageHeader("Vallox BOOST – Vallox");

    html += "<div class='card'>";

    html += "<h1>Vallox-Anlage</h1>";

    html += "<p>";
    html += "Der ESP kann versuchen, eine Vallox-Anlage ";
    html += "im lokalen Netzwerk zu finden.";
    html += "</p>";

    html += "<p>";

    html += "<a class='button' href='/vallox-scan'>";
    html += "Vallox im Netzwerk suchen";
    html += "</a>";

    html += "</p>";

    html += "</div>";


    html += "<div class='card'>";

    html += "<h2>IP-Adresse manuell eingeben</h2>";

    html += "<form action='/vallox-save' method='POST'>";

    html += "<label for='ip'>";
    html += "<b>Vallox-IP-Adresse</b>";
    html += "</label>";

    html += "<input type='text' ";
    html += "id='ip' ";
    html += "name='ip' ";
    html += "placeholder='z. B. 192.168.0.171' ";
    html += "value='";
    html += htmlEscape(valloxIP);
    html += "'>";

    html += "<button type='submit'>";
    html += "IP-Adresse speichern";
    html += "</button>";

    html += "</form>";

    html += "</div>";


    if (!valloxIP.isEmpty()) {

        html += "<div class='card'>";

        html += "<h2>Aktuelle Konfiguration</h2>";

        html += "<p>";
        html += "<b>Vallox-IP:</b><br>";
        html += valloxIP;
        html += "</p>";

        html += "<a class='button secondary' href='/vallox-clear'>";
        html += "Vallox-IP löschen";
        html += "</a>";

        html += "</div>";
    }


    html += "<div class='card'>";

    html += "<a class='button secondary' href='/config'>";
    html += "Zurück";
    html += "</a>";

    html += "</div>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Vallox-IP speichern
// ============================================================

void handleValloxSave()
{
    String ip = server.arg("ip");

    ip.trim();


    if (ip.isEmpty()) {

        String html =
            pageHeader("Vallox BOOST – Fehler");

        html += "<div class='card'>";

        html += "<h1>Keine IP-Adresse</h1>";

        html += "<p class='error'>";
        html += "Es wurde keine Vallox-IP-Adresse angegeben.";
        html += "</p>";

        html += "<a class='button' href='/vallox'>";
        html += "Zurück";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            400,
            "text/html; charset=utf-8",
            html
        );

        return;
    }


    IPAddress testIP;

    if (!testIP.fromString(ip)) {

        String html =
            pageHeader("Vallox BOOST – Fehler");

        html += "<div class='card'>";

        html += "<h1>Ungültige IP-Adresse</h1>";
        html += "<p class='error'>";
        html += htmlEscape(ip);
        html += " ist keine gültige IPv4-Adresse.";
        html += "</p>";

        html += "<a class='button' href='/vallox'>";
        html += "Zurück";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            400,
            "text/html; charset=utf-8",
            html
        );

        return;
    }


    String responseInfo;

    bool reachable =
        testValloxIP(testIP, responseInfo);


    String html =
        pageHeader("Vallox BOOST – Vallox");


    if (reachable) {

        saveValloxIP(ip);

        html += "<div class='card'>";

        html += "<h1>Vallox gespeichert</h1>";

        html += "<p class='success'>";
        html += "<b>Vallox wurde erkannt.</b>";
        html += "</p>";

        html += "<p>";
        html += "IP-Adresse:";
        html += "</p>";

        html += "<p class='ip'>";
        html += htmlEscape(ip);
        html += "</p>";

        html += "<p>";
        html += "Die Adresse wurde dauerhaft gespeichert.";
        html += "</p>";

        html += "<a class='button' href='/'>";
        html += "Zur Hauptseite";
        html += "</a>";

        html += "</div>";

    } else {

        html += "<div class='card'>";

        html += "<h1>Vallox nicht erreichbar</h1>";

        html += "<p class='error'>";
        html += "<b>Unter ";
        html += htmlEscape(ip);
        html += " wurde keine Vallox-Antwort erkannt.</b>";
        html += "</p>";

        html += "<p>";
        html += "Die IP-Adresse wurde deshalb nicht gespeichert.";
        html += "</p>";

        html += "<a class='button' href='/vallox'>";
        html += "Zurück";
        html += "</a>";

        html += "</div>";
    }


    html += pageFooter();


    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Vallox-IP löschen
// ============================================================

void handleValloxClear()
{
    clearValloxIP();

    String html =
        pageHeader("Vallox BOOST – Vallox");

    html += "<div class='card'>";

    html += "<h1>Vallox-IP gelöscht</h1>";

    html += "<p>";
    html += "Die gespeicherte Vallox-IP wurde gelöscht.";
    html += "</p>";

    html += "<a class='button' href='/vallox'>";
    html += "Zurück";
    html += "</a>";

    html += "</div>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}


// ============================================================
// Reset
// ============================================================

void handleReset()
{
    clearConfig();

    clearValloxIP();

    String html =
        pageHeader("Vallox BOOST – Reset");

    html += "<div class='card'>";

    html += "<h1>Konfiguration gelöscht</h1>";

    html += "<p>";
    html += "Der ESP wird neu gestartet und öffnet anschließend ";
    html += "wieder den Setup-AP.";
    html += "</p>";

    html += "</div>";

    html += pageFooter();

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );

    delay(1000);

    ESP.restart();
}


// ============================================================
// Manifest
// ============================================================

void handleManifest()
{
    String manifest;

    manifest += "{";

    manifest += "\"name\":\"Vallox BOOST\",";

    manifest += "\"short_name\":\"Vallox BOOST\",";

    manifest += "\"start_url\":\"/\",";

    manifest += "\"display\":\"standalone\",";

    manifest += "\"background_color\":\"#f2f4f7\",";

    manifest += "\"theme_color\":\"#1976d2\",";

    manifest += "\"description\":\"Vallox BOOST Controller\"";

    manifest += "}";

    server.send(
        200,
        "application/manifest+json",
        manifest
    );
}


// ============================================================
// Not Found
// ============================================================

void handleNotFound()
{
    if (setupMode) {

        String html =
            pageHeader("Vallox BOOST");

        html += "<div class='card'>";

        html += "<h1>Vallox BOOST</h1>";

        html += "<p>";
        html += "Setup-Modus aktiv.";
        html += "</p>";

        html += "<a class='button' href='/setup'>";
        html += "WLAN Setup";
        html += "</a>";

        html += "</div>";

        html += pageFooter();

        server.send(
            200,
            "text/html; charset=utf-8",
            html
        );

        return;
    }

    server.send(
        404,
        "text/plain",
        "404 - Nicht gefunden"
    );
}


// ============================================================
// Webserver starten
// ============================================================

void startWebServer()
{
    server.on("/", HTTP_GET, handleRoot);

    server.on("/config", HTTP_GET, handleConfig);

    server.on("/status", HTTP_GET, handleStatus);

    server.on("/details", HTTP_GET, handleDetails);

    server.on("/history", HTTP_GET, handleGraph);

    server.on("/graph-data", HTTP_GET, handleGraphData);

    server.on("/test-boost", HTTP_POST, handleValloxBoostTest);

    server.on("/test-home", HTTP_POST, handleValloxHomeTest);

    server.on("/end-boost-now", HTTP_POST, handleEndBoostNow);

    server.on("/setup", HTTP_GET, handleSetup);

    server.on("/save", HTTP_POST, handleSave);

    server.on("/boost", HTTP_GET, handleBoost);

    server.on("/boost-save", HTTP_POST, handleBoostSave);

    server.on("/vallox", HTTP_GET, handleVallox);

    server.on("/vallox-scan", HTTP_GET, handleValloxScan);

    server.on("/vallox-scan-step", HTTP_GET, handleValloxScanStep);

    server.on("/vallox-save", HTTP_POST, handleValloxSave);

    server.on("/vallox-clear", HTTP_GET, handleValloxClear);

    server.on("/reset", HTTP_GET, handleReset);

    server.on("/manifest.json", HTTP_GET, handleManifest);

    server.onNotFound(handleNotFound);

    server.begin();

    Serial.println("Webserver gestartet.");
}


void WiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info)
{
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        networkServicesStarted = false;
        Serial.print(">>> WLAN DISCONNECTED, Reason Code: ");
        Serial.println(info.wifi_sta_disconnected.reason);
    }
}



// ============================================================
// Setup
// ============================================================

void setup()
{
    bootStartedAt = millis();
    bootResetReason = esp_reset_reason();

    loadRestartInfo();

    Serial.begin(115200);

    // Den persistenten Zähler möglichst früh in jedem Boot erhöhen.
    Preferences bootPreferences;
    bootPreferences.begin("bootseq", false);
    bootSequenceCount = min(SETUP_BOOT_THRESHOLD, bootPreferences.getInt("count", 0) + 1);
    bootPreferences.putInt("count", bootSequenceCount);
    bootPreferences.end();

    Serial.print("Boot-Sequenz-Zähler: ");
    Serial.println(bootSequenceCount);

    delay(1000);

    loadBoostConfig();

    // TEST CONFIG
    Serial.println();
    Serial.println("=== BOOST-Konfiguration ===");

    Serial.print("Einschaltschwelle: +");
    Serial.print(boostConfig.onThreshold, 1);
    Serial.println(" %");

    Serial.print("Ausschaltschwelle: +");
    Serial.print(boostConfig.offThreshold, 1);
    Serial.println(" %");

    Serial.print("Messintervall: ");
    Serial.print(boostConfig.intervalSeconds);
    Serial.println(" Sekunden");

    Serial.print("Vergleichshistorie: ");
    Serial.print(boostConfig.historyMinutes);
    Serial.println(" Minuten");

/*
Preferences prefs;
prefs.begin("wifi", false);
prefs.clear();
prefs.end();
Serial.println("WLAN-Zugangsdaten wurden gelöscht!");
*/


WiFi.onEvent(WiFiEvent);

    Serial.println();
    Serial.println();
    Serial.println("========================================");
    Serial.println("Vallox BOOST");
    Serial.println("ESP32-C3");
    Serial.println("========================================");


    String ssid;
    String password;


    bool hasWiFiConfig = loadConfig(ssid, password);

    if (bootSequenceCount >= SETUP_BOOT_THRESHOLD) {
        Serial.println("Drei oder mehr schnelle Starts erkannt: Setup-AP wird aktiviert.");
        startSetupMode();
    } else if (!hasWiFiConfig) {
        Serial.println("Keine WLAN-Konfiguration gefunden: Setup-AP wird aktiviert.");
        startSetupMode();
    } else {
        Serial.println("Gespeicherte WLAN-Konfiguration gefunden.");
        setupMode = false;
        WiFi.mode(WIFI_STA);
        WiFi.begin(ssid.c_str(), password.c_str());
        lastWiFiReconnectAttempt = millis();
        Serial.println("Erster WLAN-Verbindungsversuch gestartet (nicht blockierend).");
    }

    startWebServer();
}


// ============================================================
// Loop
// ============================================================

void loop()
{
    const unsigned long now = millis();

    if (!bootCounterReset &&
        now - bootStartedAt >= BOOT_COUNTER_RESET_MS) {
        Preferences bootPreferences;
        bootPreferences.begin("bootseq", false);
        bootPreferences.putInt("count", 0);
        bootPreferences.end();
        bootSequenceCount = 0;
        bootCounterReset = true;
        Serial.println("Boot-Sequenz-Zähler nach 10 Sekunden Uptime zurückgesetzt.");
    }

    server.handleClient();

    if (setupMode) {
        dnsServer.processNextRequest();

        if (!setupApTimedOut &&
            now - setupApStartedAt >= SETUP_AP_TIMEOUT_MS) {
            Serial.println("Setup-AP-Zeitlimit erreicht (3 Minuten).");
            dnsServer.stop();
            WiFi.softAPdisconnect(true);
            WiFi.mode(WIFI_STA);
            setupMode = false;
            setupApTimedOut = true;

            String ssid;
            String password;
            if (loadConfig(ssid, password)) {
                WiFi.begin(ssid.c_str(), password.c_str());
                lastWiFiReconnectAttempt = now;
                Serial.println("WLAN-Verbindungsversuch mit gespeicherten Daten gestartet.");
            } else {
                Serial.println("Keine WLAN-Daten gespeichert. Setup-AP bleibt bis zum nächsten bewussten Setup-Aufruf aus.");
            }
        }
    }

    if (!setupMode) {
        checkDailyReboot();
        processGraphHistory();

        if (WiFi.status() == WL_CONNECTED) {
            if (!networkServicesStarted) {
                networkServicesStarted = true;
                startSystemTime();
                startMDNS();
                populateGraphDummyData();
                Serial.print("WLAN verbunden. IP: ");
                Serial.println(WiFi.localIP());
            }
            updateHumidityHistory();
        } else {
            networkServicesStarted = false;
            if (now - lastWiFiReconnectAttempt >= WIFI_RECONNECT_INTERVAL_MS) {
                String ssid;
                String password;
                if (loadConfig(ssid, password)) {
                    Serial.println("WLAN getrennt – neuer Verbindungsversuch.");
                    WiFi.mode(WIFI_STA);
                    WiFi.begin(ssid.c_str(), password.c_str());
                }
                lastWiFiReconnectAttempt = now;
            }
        }
    }

    delay(2);
}
