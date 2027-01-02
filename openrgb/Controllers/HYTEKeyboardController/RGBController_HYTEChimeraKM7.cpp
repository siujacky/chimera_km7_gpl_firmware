/*---------------------------------------------------------*\
| RGBController_HYTEChimeraKM7.cpp                          |
|                                                           |
|   RGBController for iBUYPOWER / HYTE Chimera KM7 keyboard |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RGBController_HYTEChimeraKM7.h"

/*---------------------------------------------------------*\
| Hardware-calibrated 2 x 12 physical matrix map            |
|                                                           |
| The 24 WS2812B LEDs (Z00..Z23) on the Chimera KM7 PCB are |
| wired in a clockwise 2-row serpentine loop:               |
|   - Z00..Z09: Bottom half running Right -> Left           |
|   - Z10..Z12: Left edge climbing Bottom-Left -> Top-Left  |
|   - Z13..Z21: Top half running Left -> Right              |
|   - Z22..Z23: Right edge descending Top-Right -> Bot-Right|
|                                                           |
| Mapping Z00..Z23 onto this 2 x 12 physical grid ensures   |
| all OpenRGB 2D effects sweep in true physical space       |
| (Left -> Right across Cols 0..11, Top -> Bottom Rows 0..1)|
\*---------------------------------------------------------*/
static unsigned int k_chimera_km7_matrix_map[2][12] =
{
    {  12,  11,  13,  14,  15,  16,  17,  18,  19,  20,  21,  22 },
    {  10,   9,   8,   7,   6,   5,   4,   3,   2,   1,   0,  23 }
};

static const char* k_chimera_km7_led_names[HYTE_CHIMERA_KM7_ZONES] =
{
    "Zone 00 (Numpad 2 / 5)",
    "Zone 01 (Numpad 0 / 1 / 4)",
    "Zone 02 (Up / Right Arrow)",
    "Zone 03 (Left / Down Arrow)",
    "Zone 04 (RShift / Fn / RCtrl)",
    "Zone 05 (M / Comma / Period / RAlt)",
    "Zone 06 (Spacebar Right / B / N)",
    "Zone 07 (Spacebar Left)",
    "Zone 08 (C / V)",
    "Zone 09 (LCtrl / LWin / LAlt / Z / X)",
    "Zone 10 (Caps Lock / LShift / A)",
    "Zone 11 (Tab / Q / W)",
    "Zone 12 (Esc / Tilde / 1)",
    "Zone 13 (F1-F2 / 2-3 / E)",
    "Zone 14 (F3-F4 / 4-5 / R-T)",
    "Zone 15 (F5-F6 / 6-7 / Y-U)",
    "Zone 16 (F7-F8 / 8-9 / I-O)",
    "Zone 17 (F9-F10 / 0 / Minus / P)",
    "Zone 18 (F11-F12 / Backspace / Enter)",
    "Zone 19 (Nav Cluster Ins-PgDn)",
    "Zone 20 (Num Lock / KP7 / KP8)",
    "Zone 21 (KP Multiply / Minus / KP9)",
    "Zone 22 (KP Plus / KP6)",
    "Zone 23 (KP3 / KP Dot / KP Enter)"
};

RGBController_HYTEChimeraKM7::RGBController_HYTEChimeraKM7(HYTEChimeraKM7Controller* controller_ptr)
{
    controller                  = controller_ptr;

    name                        = controller->GetDeviceName();
    vendor                      = "HYTE / iBUYPOWER";
    type                        = DEVICE_TYPE_KEYBOARD;
    description                 = "iBUYPOWER Chimera KM7 Keyboard Device";
    version                     = controller->GetFirmwareVersion();
    location                    = controller->GetDeviceLocation();
    serial                      = controller->GetSerialString();

    bool            is_gpl      = controller->IsGPLFirmware();
    unsigned int    save_flag   = is_gpl ? MODE_FLAG_MANUAL_SAVE : MODE_FLAG_AUTOMATIC_SAVE;
    unsigned char   init_mode   = controller->GetInitialMode();
    unsigned char   init_br     = controller->GetInitialBrightness();
    unsigned char   init_spd    = controller->GetInitialSpeed();
    RGBColor        init_color  = controller->GetInitialStaticColor();

    mode Direct;
    Direct.name                 = "Direct";
    Direct.value                = HYTE_CHIMERA_KM7_MODE_DIRECT;
    Direct.flags                = MODE_FLAG_HAS_PER_LED_COLOR | (is_gpl ? MODE_FLAG_HAS_BRIGHTNESS : 0);
    Direct.color_mode           = MODE_COLORS_PER_LED;
    if(is_gpl)
    {
        Direct.brightness_min   = HYTE_CHIMERA_KM7_BRIGHTNESS_DIRECT_MIN;
        Direct.brightness_max   = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        Direct.brightness       = (init_br >= (unsigned char)HYTE_CHIMERA_KM7_BRIGHTNESS_DIRECT_MIN)
                                ? (unsigned int)init_br
                                : (unsigned int)HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
    }
    modes.push_back(Direct);

    mode Custom;
    Custom.name                 = "Custom";
    Custom.value                = HYTE_CHIMERA_KM7_MODE_CUSTOM;
    Custom.flags                = MODE_FLAG_HAS_PER_LED_COLOR | (is_gpl ? MODE_FLAG_HAS_BRIGHTNESS : 0) | save_flag;
    Custom.color_mode           = MODE_COLORS_PER_LED;
    if(is_gpl)
    {
        Custom.brightness_min   = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        Custom.brightness_max   = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        Custom.brightness       = init_br;
    }
    modes.push_back(Custom);

    mode RainbowWave;
    RainbowWave.name            = "Rainbow Wave";
    RainbowWave.value           = HYTE_CHIMERA_KM7_MODE_WAVE;
    RainbowWave.flags           = (is_gpl ? (MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS) : 0) | save_flag;
    RainbowWave.color_mode      = MODE_COLORS_NONE;
    if(is_gpl)
    {
        RainbowWave.speed_min       = HYTE_CHIMERA_KM7_SPEED_MIN;
        RainbowWave.speed_max       = HYTE_CHIMERA_KM7_SPEED_MAX;
        RainbowWave.speed           = init_spd;
        RainbowWave.brightness_min  = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        RainbowWave.brightness_max  = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        RainbowWave.brightness      = init_br;
    }
    modes.push_back(RainbowWave);

    mode Static;
    Static.name                 = "Static";
    Static.value                = HYTE_CHIMERA_KM7_MODE_STATIC;
    Static.flags                = MODE_FLAG_HAS_MODE_SPECIFIC_COLOR | (is_gpl ? MODE_FLAG_HAS_BRIGHTNESS : 0) | save_flag;
    Static.color_mode           = MODE_COLORS_MODE_SPECIFIC;
    Static.colors_min           = 1;
    Static.colors_max           = 1;
    Static.colors.resize(1, init_color);
    if(is_gpl)
    {
        Static.brightness_min   = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        Static.brightness_max   = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        Static.brightness       = init_br;
    }
    modes.push_back(Static);

    mode Breathing;
    Breathing.name              = "Breathing";
    Breathing.value             = HYTE_CHIMERA_KM7_MODE_BREATHE;
    Breathing.flags             = MODE_FLAG_HAS_MODE_SPECIFIC_COLOR | (is_gpl ? (MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS) : 0) | save_flag;
    Breathing.color_mode        = MODE_COLORS_MODE_SPECIFIC;
    Breathing.colors_min        = 1;
    Breathing.colors_max        = 1;
    Breathing.colors.resize(1, init_color);
    if(is_gpl)
    {
        Breathing.speed_min         = HYTE_CHIMERA_KM7_SPEED_MIN;
        Breathing.speed_max         = HYTE_CHIMERA_KM7_SPEED_MAX;
        Breathing.speed             = init_spd;
        Breathing.brightness_min    = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        Breathing.brightness_max    = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        Breathing.brightness        = init_br;
    }
    modes.push_back(Breathing);

    mode SpectrumCycle;
    SpectrumCycle.name          = "Spectrum Cycle";
    SpectrumCycle.value         = HYTE_CHIMERA_KM7_MODE_SPECTRUM;
    SpectrumCycle.flags         = (is_gpl ? (MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS) : 0) | save_flag;
    SpectrumCycle.color_mode    = MODE_COLORS_NONE;
    if(is_gpl)
    {
        SpectrumCycle.speed_min         = HYTE_CHIMERA_KM7_SPEED_MIN;
        SpectrumCycle.speed_max         = HYTE_CHIMERA_KM7_SPEED_MAX;
        SpectrumCycle.speed             = init_spd;
        SpectrumCycle.brightness_min    = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        SpectrumCycle.brightness_max    = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        SpectrumCycle.brightness        = init_br;
    }
    modes.push_back(SpectrumCycle);

    if(is_gpl)
    {
        mode ReactiveRipple;
        ReactiveRipple.name             = "Reactive Ripple";
        ReactiveRipple.value            = HYTE_CHIMERA_KM7_MODE_RIPPLE;
        ReactiveRipple.flags            = MODE_FLAG_HAS_MODE_SPECIFIC_COLOR | MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS | MODE_FLAG_MANUAL_SAVE;
        ReactiveRipple.color_mode       = MODE_COLORS_MODE_SPECIFIC;
        ReactiveRipple.colors_min       = 1;
        ReactiveRipple.colors_max       = 1;
        ReactiveRipple.colors.resize(1, init_color);
        ReactiveRipple.speed_min        = HYTE_CHIMERA_KM7_SPEED_MIN;
        ReactiveRipple.speed_max        = HYTE_CHIMERA_KM7_SPEED_MAX;
        ReactiveRipple.speed            = init_spd;
        ReactiveRipple.brightness_min   = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        ReactiveRipple.brightness_max   = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        ReactiveRipple.brightness       = init_br;
        modes.push_back(ReactiveRipple);

        mode ThermalHeatmap;
        ThermalHeatmap.name             = "Thermal Heatmap";
        ThermalHeatmap.value            = HYTE_CHIMERA_KM7_MODE_HEATMAP;
        ThermalHeatmap.flags            = MODE_FLAG_HAS_SPEED | MODE_FLAG_HAS_BRIGHTNESS | MODE_FLAG_MANUAL_SAVE;
        ThermalHeatmap.color_mode       = MODE_COLORS_NONE;
        ThermalHeatmap.speed_min        = HYTE_CHIMERA_KM7_SPEED_MIN;
        ThermalHeatmap.speed_max        = HYTE_CHIMERA_KM7_SPEED_MAX;
        ThermalHeatmap.speed            = init_spd;
        ThermalHeatmap.brightness_min   = HYTE_CHIMERA_KM7_BRIGHTNESS_MIN;
        ThermalHeatmap.brightness_max   = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        ThermalHeatmap.brightness       = init_br;
        modes.push_back(ThermalHeatmap);
    }

    mode Off;
    Off.name                    = "Off";
    Off.value                   = HYTE_CHIMERA_KM7_MODE_OFF;
    Off.flags                   = save_flag;
    Off.color_mode              = MODE_COLORS_NONE;
    modes.push_back(Off);

    SetupZones();

    /*-----------------------------------------------------*\
    | Sync active_mode with the keyboard's live mode so     |
    | detection never blanks or overrides active lighting.  |
    \*-----------------------------------------------------*/
    active_mode = 0;
    if(is_gpl)
    {
        for(unsigned int m = 0; m < modes.size(); m++)
        {
            if(modes[m].value == (int)init_mode)
            {
                active_mode = (int)m;
                break;
            }
        }
    }
}

RGBController_HYTEChimeraKM7::~RGBController_HYTEChimeraKM7()
{
    Shutdown();

    delete controller;
}

void RGBController_HYTEChimeraKM7::SetupZones()
{
    zone keyboard_zone;

    keyboard_zone.name          = "Keyboard Zones";
    keyboard_zone.type          = ZONE_TYPE_MATRIX;
    keyboard_zone.leds_min      = HYTE_CHIMERA_KM7_ZONES;
    keyboard_zone.leds_max      = HYTE_CHIMERA_KM7_ZONES;
    keyboard_zone.leds_count    = HYTE_CHIMERA_KM7_ZONES;
    keyboard_zone.matrix_map    = matrix_map_type(2, 12, (unsigned int*)k_chimera_km7_matrix_map);

    zones.push_back(keyboard_zone);

    for(unsigned int led_idx = 0; led_idx < HYTE_CHIMERA_KM7_ZONES; led_idx++)
    {
        led new_led;
        new_led.name            = k_chimera_km7_led_names[led_idx];
        new_led.value           = led_idx;
        leds.push_back(new_led);
    }

    SetupColors();

    RGBColor init_zones[HYTE_CHIMERA_KM7_ZONES];
    controller->GetInitialZoneColors(init_zones);

    for(unsigned int i = 0; i < HYTE_CHIMERA_KM7_ZONES && i < colors.size(); i++)
    {
        colors[i]               = init_zones[i];
    }
}

void RGBController_HYTEChimeraKM7::DeviceUpdateLEDs()
{
    if(active_mode < 0 || (unsigned int)active_mode >= modes.size())
    {
        return;
    }

    /*-----------------------------------------------------*\
    | Only stream per-zone RGB frames when in a per-LED     |
    | mode (Direct or Custom); streaming 0x08 F8 during a   |
    | hardware animation would force the MCU into Custom.   |
    \*-----------------------------------------------------*/
    if(modes[active_mode].color_mode == MODE_COLORS_PER_LED && colors.size() >= HYTE_CHIMERA_KM7_ZONES)
    {
        controller->SendZoneColors(colors.data());
    }
}

void RGBController_HYTEChimeraKM7::DeviceUpdateZoneLEDs(int /*zone*/)
{
    DeviceUpdateLEDs();
}

void RGBController_HYTEChimeraKM7::DeviceUpdateSingleLED(int /*led*/)
{
    DeviceUpdateLEDs();
}

void RGBController_HYTEChimeraKM7::DeviceUpdateMode()
{
    if(active_mode < 0 || (unsigned int)active_mode >= modes.size())
    {
        return;
    }

    const mode& cur = modes[active_mode];

    if(cur.value == HYTE_CHIMERA_KM7_MODE_DIRECT)
    {
        unsigned char br = (cur.flags & MODE_FLAG_HAS_BRIGHTNESS)
                         ? (unsigned char)cur.brightness
                         : (unsigned char)HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        controller->EnterDirectMode(br);

        if(colors.size() >= HYTE_CHIMERA_KM7_ZONES)
        {
            controller->SendZoneColors(colors.data());
        }
        return;
    }

    unsigned char br    = (cur.flags & MODE_FLAG_HAS_BRIGHTNESS)
                        ? (unsigned char)cur.brightness
                        : (unsigned char)HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
    unsigned char spd   = (cur.flags & MODE_FLAG_HAS_SPEED)
                        ? (unsigned char)cur.speed
                        : controller->GetInitialSpeed();
    RGBColor      col   = ((cur.flags & MODE_FLAG_HAS_MODE_SPECIFIC_COLOR) && !cur.colors.empty())
                        ? cur.colors[0]
                        : controller->GetInitialStaticColor();

    controller->SetHardwareMode((unsigned char)cur.value, br, spd, col);

    if(cur.value == HYTE_CHIMERA_KM7_MODE_CUSTOM && colors.size() >= HYTE_CHIMERA_KM7_ZONES)
    {
        controller->SendZoneColors(colors.data());
    }
}

void RGBController_HYTEChimeraKM7::DeviceSaveMode()
{
    DeviceUpdateMode();
    controller->SaveToFlash();
}
