#include "data/profiles.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <memory>
#include "config/timing_config.h"
#include "data/factory_settings.h"
#include "hal/log.h"
#include "obd/pid_database.h"

static const char *const SETTINGS_PATH = "/settings.json";
static constexpr size_t SETTINGS_MAX_BYTES = 16384; // максимум профилей и страниц с отступами

static gc::Settings settings;
Profile *const profiles = settings.profiles;
uint8_t totalProfiles = 0;

volatile uint8_t currentProfile = 0;
volatile uint8_t currentPage = 0;

static uint8_t lastPage[gc::MAX_PROFILES]; // страница, на которой оставили каждый профиль
static uint64_t savedPosition = 0;         // то, что лежит во флеше: профиль и lastPage
static_assert(gc::MAX_PROFILES == 4, "position is packed into 4 page bytes + profile byte");

// Неизвестный PID ломает разбор всего запроса, поэтому такой файл не принимаем целиком.
static bool allPidsKnown()
{
    for (uint8_t i = 0; i < settings.profileCount; i++)
        for (uint8_t j = 0; j < profiles[i].pageCount; j++)
            for (uint16_t pid : profiles[i].pages[j].paramPids)
                if (pid != 0 && !findPidEntry(pid))
                {
                    LOGW("CFG", "unknown PID %04X", pid);
                    return false;
                }
    return true;
}

static bool loadFromFile()
{
    if (!LittleFS.begin(true) || !LittleFS.exists(SETTINGS_PATH))
        return false;
    File f = LittleFS.open(SETTINGS_PATH, FILE_READ);
    const size_t len = f ? f.size() : 0;
    if (len == 0 || len > SETTINGS_MAX_BYTES)
    {
        LOGW("CFG", "%s: bad size %u", SETTINGS_PATH, (unsigned)len);
        return false;
    }
    std::unique_ptr<char[]> buf(new (std::nothrow) char[len]);
    if (!buf || f.read((uint8_t *)buf.get(), len) != len || !gc::parseSettings(buf.get(), len, settings) || !allPidsKnown())
    {
        LOGW("CFG", "%s rejected", SETTINGS_PATH);
        return false;
    }
    return true;
}

static uint64_t position()
{
    lastPage[currentProfile] = currentPage;
    uint64_t pos = (uint64_t)currentProfile << 32;
    for (uint8_t i = 0; i < gc::MAX_PROFILES; i++)
        pos |= (uint64_t)lastPage[i] << (8 * i);
    return pos;
}

static void restorePosition()
{
    Preferences prefs;
    if (!prefs.begin("ui", false)) // false: создаёт раздел при первом запуске, без ошибки в логе
        return;
    savedPosition = prefs.getULong64("state", 0);
    for (uint8_t i = 0; i < totalProfiles; i++)
    {
        const uint8_t page = (savedPosition >> (8 * i)) & 0xFF;
        lastPage[i] = page < profiles[i].pageCount ? page : 0; // настройки могли измениться
    }
    const uint8_t profile = (savedPosition >> 32) & 0xFF;
    currentProfile = profile < totalProfiles ? profile : 0;
    currentPage = lastPage[currentProfile];
}

void switchProfile(uint8_t profile)
{
    lastPage[currentProfile] = currentPage;
    currentProfile = profile;
    currentPage = lastPage[profile];
}

void initProfiles()
{
    const bool fromFile = loadFromFile();
    if (!fromFile)
        gc::parseSettings(FACTORY_SETTINGS, sizeof(FACTORY_SETTINGS) - 1, settings); // проверено тестом
    totalProfiles = settings.profileCount;
    restorePosition();
    LOGI("CFG", "settings: %s, revision %lu", fromFile ? "file" : "factory", (unsigned long)settings.revision);
}

// Пишем во флеш только после паузы: перелистывание страниц не должно изнашивать память.
void profilesTick(uint32_t nowMs)
{
    static uint64_t seen = 0;
    static uint32_t seenSinceMs = 0;
    const uint64_t pos = position();
    if (pos != seen)
    {
        seen = pos;
        seenSinceMs = nowMs;
        return;
    }
    if (pos == savedPosition || nowMs - seenSinceMs < POSITION_SAVE_MS)
        return;
    savedPosition = pos; // и при ошибке записи не повторяем на каждом цикле
    Preferences prefs;
    if (!prefs.begin("ui", false) || prefs.putULong64("state", pos) == 0)
        LOGW("CFG", "page position not saved");
}
