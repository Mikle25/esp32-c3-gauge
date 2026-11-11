#include "ui/tft/tft_display.h"
#include "config/display_config.h"

#if defined(DISPLAY_TFT)

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GC9A01A.h>
#include <lvgl.h>
#include "config/hardware_config.h"
#include "ui/tft/tft_screens.h"
#include "hal/log.h"

static SPIClass tftSpi(FSPI);
static Adafruit_GC9A01A tft(&tftSpi, TFT_DC, TFT_CS, TFT_RST);

// Частичный draw-буфер (1/4 экрана) — экономит RAM
static constexpr uint32_t DRAW_BUF_LINES = 60;
static uint8_t drawBuf[TFT_WIDTH * DRAW_BUF_LINES * 2] __attribute__((aligned(4)));

// Счётчик FPS: включается флагом сборки -D TFT_FPS_LOG, печатает раз в секунду в Serial
#if defined(TFT_FPS_LOG)
static uint32_t statFrames = 0, statFlushUs = 0, statPixels = 0, statLastMs = 0;
#endif

static void flushCb(lv_display_t *disp, const lv_area_t *area, uint8_t *px)
{
#if defined(TFT_FPS_LOG)
    uint32_t t0 = micros();
#endif
    uint32_t w = lv_area_get_width(area);
    uint32_t h = lv_area_get_height(area);
    tft.startWrite();
    tft.setAddrWindow(area->x1, area->y1, w, h);
    tft.writePixels((uint16_t *)px, w * h); // на ESP32 библиотека сама меняет порядок байтов
    tft.endWrite();
#if defined(TFT_FPS_LOG)
    statFlushUs += micros() - t0;
    statPixels += w * h;
    if (lv_display_flush_is_last(disp))
        statFrames++; // кадр = полностью отрисованное изменение (кадры без изменений не считаются)
#endif
    lv_display_flush_ready(disp);
}

static uint32_t tickCb() { return millis(); }

void TftDisplay::begin()
{
    if (TFT_BL >= 0)
    {
        pinMode(TFT_BL, OUTPUT);
        digitalWrite(TFT_BL, HIGH);
    }

    tftSpi.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
    tft.begin(TFT_SPI_HZ);
    tft.setRotation(TFT_ROTATION);
    tft.fillScreen(0x0000);

    lv_init();
    lv_tick_set_cb(tickCb);

    lv_display_t *disp = lv_display_create(TFT_WIDTH, TFT_HEIGHT);
    lv_display_set_flush_cb(disp, flushCb);
    lv_display_set_buffers(disp, drawBuf, nullptr, sizeof(drawBuf), LV_DISPLAY_RENDER_MODE_PARTIAL);

    screensCreate();
    LOGI("TFT", "GC9A01 %ux%u + LVGL %d.%d.%d ready", TFT_WIDTH, TFT_HEIGHT,
         LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);
}

void TftDisplay::showBootLogo()
{
    lv_screen_load(screenBoot());
    unsigned long until = millis() + 2000;
    while (millis() < until)
    {
        lv_timer_handler();
        delay(5);
    }
}

void TftDisplay::showMessage(const char *text)
{
    screensShowMessage(text);
    lv_timer_handler();
    lv_refr_now(nullptr);
}

void TftDisplay::render()
{
    screensUpdate();
#if defined(TFT_FPS_LOG)
    uint32_t t0 = micros();
#endif
    lv_timer_handler();
#if defined(TFT_FPS_LOG)
    static uint32_t statRenderUs = 0, statCalls = 0;
    statRenderUs += micros() - t0;
    statCalls++;
    uint32_t now = millis();
    if (now - statLastMs >= 1000)
    {
        LOGI("FPS", "frames=%u  flush=%ums  pixels=%u (%u%% of screen)  lvgl=%ums/call",
             (unsigned)statFrames, (unsigned)(statFlushUs / 1000), (unsigned)statPixels,
             (unsigned)(statPixels * 100UL / (TFT_WIDTH * TFT_HEIGHT) / (statFrames ? statFrames : 1)),
             (unsigned)(statRenderUs / 1000 / statCalls));
        statFrames = statFlushUs = statPixels = statRenderUs = statCalls = 0;
        statLastMs = now;
    }
#endif
}

#endif // DISPLAY_TFT
