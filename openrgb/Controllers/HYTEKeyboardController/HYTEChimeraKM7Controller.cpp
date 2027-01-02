/*---------------------------------------------------------*\
| HYTEChimeraKM7Controller.cpp                              |
|                                                           |
|   Driver for iBUYPOWER / HYTE Chimera KM7 keyboard        |
|   (USB VID:PID 0x3402:0x0301, Sino Wealth SH68F903A)      |
|   Supports both Stock OEM and GPLv3 v2.4+ / v2.5+ FW      |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <cstdio>
#include <cstring>
#include <set>
#include "HYTEChimeraKM7Controller.h"
#include "StringUtils.h"

/*---------------------------------------------------------*\
| Multi-collection path deduplication                       |
|                                                           |
| Chimera KM7 Interface 1 declares two top-level Vendor HID |
| collections with Usage Page 0xFF00, Usage 0x0001:         |
|   - Report ID 0x05 (6-byte ISP bootloader trigger)        |
|   - Report ID 0x08 (33-byte RGB / Vendor control channel) |
|                                                           |
| On Windows hidapi enumerates two distinct collection      |
| paths (Col04 fails GET_REPORT(0x08), Col06 succeeds).     |
| On Linux hidapi-hidraw enumerates the same /dev/hidrawX   |
| path twice; tracking claimed paths guarantees exactly one |
| RGBController instance and releases cleanly on hotplug.   |
\*---------------------------------------------------------*/
static std::mutex               s_claimed_paths_mutex;
static std::set<std::string>    s_claimed_paths;

/*---------------------------------------------------------*\
| 7 hardware preset RGB colors (indices 0..6)               |
\*---------------------------------------------------------*/
static const unsigned char k_chimera_preset_rgb[7][3] =
{
    { 255,   0,   0 },  /* 0: Red       */
    {   0, 255,   0 },  /* 1: Green     */
    {   0,   0, 255 },  /* 2: Blue      */
    { 255, 200,   0 },  /* 3: Yellow    */
    {   0, 255, 220 },  /* 4: Cyan      */
    { 255,   0, 180 },  /* 5: Magenta   */
    { 255, 240, 230 }   /* 6: White     */
};

bool HYTEChimeraKM7Controller::IsPathClaimed(const char* path)
{
    if(path == nullptr)
    {
        return(false);
    }

    std::lock_guard<std::mutex> lock(s_claimed_paths_mutex);
    return(s_claimed_paths.find(std::string(path)) != s_claimed_paths.end());
}

bool HYTEChimeraKM7Controller::ProbeAndClaim(
    hid_device*     dev_handle,
    const char*     path,
    unsigned char   info_buf[HYTE_CHIMERA_KM7_REPORT_SIZE]
)
{
    if(dev_handle == nullptr || path == nullptr)
    {
        return(false);
    }

    /*-----------------------------------------------------*\
    | Probe Feature Report 0x08 (up to 2 reads in case a    |
    | concurrent tool had queued a 1-shot readback query).  |
    | On Windows Col04 (Report ID 0x05 only), the first     |
    | call returns < 0 and is rejected immediately.         |
    \*-----------------------------------------------------*/
    bool valid_sig = false;

    for(int attempt = 0; attempt < 2; attempt++)
    {
        memset(info_buf, 0x00, HYTE_CHIMERA_KM7_REPORT_SIZE);
        info_buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;

        int ret = hid_get_feature_report(dev_handle, info_buf, HYTE_CHIMERA_KM7_REPORT_SIZE);
        if(ret < 4)
        {
            return(false);
        }

        if(info_buf[0] == HYTE_CHIMERA_KM7_REPORT_ID &&
           info_buf[1] == HYTE_CHIMERA_KM7_SIG_BYTE1 &&
           info_buf[2] == HYTE_CHIMERA_KM7_SIG_BYTE2 &&
           info_buf[3] == HYTE_CHIMERA_KM7_ZONES)
        {
            valid_sig = true;
            break;
        }
    }

    if(!valid_sig)
    {
        return(false);
    }

    std::lock_guard<std::mutex> lock(s_claimed_paths_mutex);
    std::string path_str(path);

    if(s_claimed_paths.find(path_str) != s_claimed_paths.end())
    {
        return(false);
    }

    s_claimed_paths.insert(path_str);
    return(true);
}

void HYTEChimeraKM7Controller::ReleaseClaimedPath(const std::string& path)
{
    if(path.empty())
    {
        return;
    }

    std::lock_guard<std::mutex> lock(s_claimed_paths_mutex);
    s_claimed_paths.erase(path);
}

unsigned char HYTEChimeraKM7Controller::FindNearestPresetIndex(RGBColor color)
{
    int             r        = (int)RGBGetRValue(color);
    int             g        = (int)RGBGetGValue(color);
    int             b        = (int)RGBGetBValue(color);
    unsigned char   best_idx = 0;
    int             best_err = 0x7FFFFFFF;

    for(unsigned char i = 0; i < 7; i++)
    {
        int dr  = r - (int)k_chimera_preset_rgb[i][0];
        int dg  = g - (int)k_chimera_preset_rgb[i][1];
        int db  = b - (int)k_chimera_preset_rgb[i][2];
        int err = (dr * dr) + (dg * dg) + (db * db);

        if(err < best_err)
        {
            best_err = err;
            best_idx = i;
        }
    }

    return(best_idx);
}

HYTEChimeraKM7Controller::HYTEChimeraKM7Controller(
    hid_device*         dev_handle,
    const char*         path,
    const std::string&  dev_name,
    const unsigned char info_buf[HYTE_CHIMERA_KM7_REPORT_SIZE]
)
{
    dev             = dev_handle;
    raw_path        = (path != nullptr) ? path : "";
    location        = "HID: " + raw_path;
    name            = dev_name;
    direct_active   = false;

    wchar_t serial_wchar[128];
    memset(serial_wchar, 0, sizeof(serial_wchar));
    if(dev != nullptr && hid_get_serial_number_string(dev, serial_wchar, 127) == 0)
    {
        serial      = StringUtils::wchar_to_char(serial_wchar);
    }

    is_gpl_firmware = ((info_buf[13] & HYTE_CHIMERA_KM7_FLAG_GPL_FW) != 0) &&
                      (memcmp(&info_buf[14], "GPLv3", 5) == 0);

    char ver_buf[64];
    if(is_gpl_firmware)
    {
        snprintf(ver_buf, sizeof(ver_buf), "GPLv3 v%u.%u.%u",
                 (unsigned int)info_buf[4],
                 (unsigned int)info_buf[5],
                 (unsigned int)info_buf[27]);
    }
    else
    {
        snprintf(ver_buf, sizeof(ver_buf), "Stock OEM v%u.%u",
                 (unsigned int)info_buf[4],
                 (unsigned int)info_buf[5]);
    }
    version = ver_buf;

    if(is_gpl_firmware)
    {
        initial_mode            = (info_buf[6] <= (unsigned char)HYTE_CHIMERA_KM7_MODE_HEATMAP)
                                ? info_buf[6]
                                : (unsigned char)HYTE_CHIMERA_KM7_MODE_WAVE;
        initial_brightness      = (info_buf[7] <= (unsigned char)HYTE_CHIMERA_KM7_BRIGHTNESS_MAX)
                                ? info_buf[7]
                                : (unsigned char)HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        initial_speed           = (info_buf[8] <= (unsigned char)HYTE_CHIMERA_KM7_SPEED_MAX)
                                ? info_buf[8]
                                : (unsigned char)2;
        initial_static_color    = ToRGBColor(info_buf[10], info_buf[11], info_buf[12]);

        if(initial_static_color == 0 && info_buf[9] < 7)
        {
            unsigned char idx   = info_buf[9];
            initial_static_color = ToRGBColor(
                k_chimera_preset_rgb[idx][0],
                k_chimera_preset_rgb[idx][1],
                k_chimera_preset_rgb[idx][2]
            );
        }
    }
    else
    {
        initial_mode            = HYTE_CHIMERA_KM7_MODE_WAVE;
        initial_brightness      = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
        initial_speed           = 2;
        initial_static_color    = ToRGBColor(0, 255, 220);
    }

    last_speed          = initial_speed;
    last_static_color   = initial_static_color;

    /*-----------------------------------------------------*\
    | Seed default rainbow palette, then overwrite with     |
    | live saved 24-zone custom palette if GPLv3 readback   |
    | (0xA2) is supported.                                  |
    \*-----------------------------------------------------*/
    for(unsigned int z = 0; z < HYTE_CHIMERA_KM7_ZONES; z++)
    {
        unsigned int phase = (z * 10u) & 0xFFu;
        unsigned char r, g, b;

        if(phase < 85u)
        {
            r = (unsigned char)(255u - phase * 3u);
            g = (unsigned char)(phase * 3u);
            b = 0;
        }
        else if(phase < 170u)
        {
            unsigned int p = phase - 85u;
            r = 0;
            g = (unsigned char)(255u - p * 3u);
            b = (unsigned char)(p * 3u);
        }
        else
        {
            unsigned int p = phase - 170u;
            r = (unsigned char)(p * 3u);
            g = 0;
            b = (unsigned char)(255u - p * 3u);
        }

        initial_zone_colors[z] = ToRGBColor(r, g, b);
    }

    if(is_gpl_firmware)
    {
        ReadZonesLocked(initial_zone_colors);
    }
}

HYTEChimeraKM7Controller::~HYTEChimeraKM7Controller()
{
    {
        std::lock_guard<std::mutex> lock(io_mutex);
        if(dev != nullptr)
        {
            hid_close(dev);
            dev = nullptr;
        }
    }

    ReleaseClaimedPath(raw_path);
}

std::string HYTEChimeraKM7Controller::GetDeviceLocation() const
{
    return(location);
}

std::string HYTEChimeraKM7Controller::GetDeviceName() const
{
    return(name);
}

std::string HYTEChimeraKM7Controller::GetFirmwareVersion() const
{
    return(version);
}

std::string HYTEChimeraKM7Controller::GetSerialString() const
{
    return(serial);
}

bool HYTEChimeraKM7Controller::IsGPLFirmware() const
{
    return(is_gpl_firmware);
}

unsigned char HYTEChimeraKM7Controller::GetInitialMode() const
{
    return(initial_mode);
}

unsigned char HYTEChimeraKM7Controller::GetInitialBrightness() const
{
    return(initial_brightness);
}

unsigned char HYTEChimeraKM7Controller::GetInitialSpeed() const
{
    return(initial_speed);
}

RGBColor HYTEChimeraKM7Controller::GetInitialStaticColor() const
{
    return(initial_static_color);
}

void HYTEChimeraKM7Controller::GetInitialZoneColors(RGBColor out_colors[HYTE_CHIMERA_KM7_ZONES]) const
{
    memcpy(out_colors, initial_zone_colors, sizeof(initial_zone_colors));
}

bool HYTEChimeraKM7Controller::ReadZonesLocked(RGBColor out_colors[HYTE_CHIMERA_KM7_ZONES])
{
    if(dev == nullptr)
    {
        return(false);
    }

    static const unsigned char k_starts[3] = { 0, 9, 18 };
    unsigned char buf[HYTE_CHIMERA_KM7_REPORT_SIZE];

    for(int chunk = 0; chunk < 3; chunk++)
    {
        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_GPL_READ_ZONES;
        buf[2] = k_starts[chunk];
        buf[3] = 0x01; /* 1 = saved/custom 24-zone palette */

        if(hid_send_feature_report(dev, buf, sizeof(buf)) < 0)
        {
            return(false);
        }

        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;

        if(hid_get_feature_report(dev, buf, sizeof(buf)) < 4)
        {
            return(false);
        }

        if(buf[1] != HYTE_CHIMERA_KM7_CMD_GPL_READ_ZONES || buf[2] != k_starts[chunk])
        {
            return(false);
        }

        unsigned int start = buf[2];
        unsigned int count = buf[3];

        for(unsigned int i = 0; i < count && (start + i) < HYTE_CHIMERA_KM7_ZONES && (4u + i * 3u + 2u) < sizeof(buf); i++)
        {
            unsigned char r = buf[4u + i * 3u];
            unsigned char g = buf[4u + i * 3u + 1u];
            unsigned char b = buf[4u + i * 3u + 2u];
            out_colors[start + i] = ToRGBColor(r, g, b);
        }
    }

    return(true);
}

void HYTEChimeraKM7Controller::ClearSpotlightLocked()
{
    if(!is_gpl_firmware || dev == nullptr)
    {
        return;
    }

    unsigned char buf[HYTE_CHIMERA_KM7_REPORT_SIZE];
    memset(buf, 0x00, sizeof(buf));
    buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
    buf[1] = HYTE_CHIMERA_KM7_CMD_GPL_SET_ZONE;
    buf[6] = HYTE_CHIMERA_KM7_SPOT_EXIT;

    hid_send_feature_report(dev, buf, sizeof(buf));
}

void HYTEChimeraKM7Controller::EnterDirectMode(unsigned char brightness)
{
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev == nullptr)
    {
        return;
    }

    if(brightness < HYTE_CHIMERA_KM7_BRIGHTNESS_DIRECT_MIN)
    {
        brightness = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
    }
    else if(brightness > HYTE_CHIMERA_KM7_BRIGHTNESS_MAX)
    {
        brightness = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
    }

    unsigned char buf[HYTE_CHIMERA_KM7_REPORT_SIZE];

    if(is_gpl_firmware)
    {
        ClearSpotlightLocked();

        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_GPL_SET_RGB;
        buf[2] = HYTE_CHIMERA_KM7_MODE_CUSTOM;
        buf[3] = brightness;
        buf[4] = last_speed;
        buf[5] = (unsigned char)RGBGetRValue(last_static_color);
        buf[6] = (unsigned char)RGBGetGValue(last_static_color);
        buf[7] = (unsigned char)RGBGetBValue(last_static_color);
        buf[8] = FindNearestPresetIndex(last_static_color);
        buf[9] = 0x00; /* RAM only: zero Flash wear during Direct streaming */

        hid_send_feature_report(dev, buf, sizeof(buf));
    }
    else if(!direct_active)
    {
        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_SW_MODE;
        buf[2] = HYTE_CHIMERA_KM7_SUB_SW_MODE;
        buf[3] = 0x00; /* 0 = Software / Direct streaming mode */

        hid_send_feature_report(dev, buf, sizeof(buf));
    }

    direct_active = true;
}

void HYTEChimeraKM7Controller::SendZoneColors(const RGBColor* zone_colors)
{
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev == nullptr || zone_colors == nullptr)
    {
        return;
    }

    /*-----------------------------------------------------*\
    | 24-zone RGB stream over Feature Report 0x08:          |
    |   Packet 1: [0x08, 0x08, 0xF8, 0x01, 0, 0, Z00..Z08]  |
    |   Packet 2: [0x08, 0x08, 0xF8, 0x02, 0, 0, Z09..Z17]  |
    |   Packet 3: [0x08, 0x08, 0xF8, 0x03, 0, 0, Z18..Z23]  |
    | Packet 3 triggers atomic WS2812B flush in firmware.   |
    \*-----------------------------------------------------*/
    if(!is_gpl_firmware && !direct_active)
    {
        unsigned char sw_buf[HYTE_CHIMERA_KM7_REPORT_SIZE];
        memset(sw_buf, 0x00, sizeof(sw_buf));
        sw_buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        sw_buf[1] = HYTE_CHIMERA_KM7_CMD_SW_MODE;
        sw_buf[2] = HYTE_CHIMERA_KM7_SUB_SW_MODE;
        sw_buf[3] = 0x00;
        hid_send_feature_report(dev, sw_buf, sizeof(sw_buf));
        direct_active = true;
    }

    static const unsigned int k_pkt_start[3] = {  0,  9, 18 };
    static const unsigned int k_pkt_count[3] = {  9,  9,  6 };

    unsigned char buf[HYTE_CHIMERA_KM7_REPORT_SIZE];

    for(unsigned int pkt = 0; pkt < 3; pkt++)
    {
        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_ZONE_STREAM;
        buf[2] = HYTE_CHIMERA_KM7_SUB_ZONE_STREAM;
        buf[3] = (unsigned char)(pkt + 1u);

        unsigned int start = k_pkt_start[pkt];
        unsigned int count = k_pkt_count[pkt];

        for(unsigned int i = 0; i < count; i++)
        {
            RGBColor c          = zone_colors[start + i];
            buf[6u + i * 3u]    = (unsigned char)RGBGetRValue(c);
            buf[6u + i * 3u + 1u] = (unsigned char)RGBGetGValue(c);
            buf[6u + i * 3u + 2u] = (unsigned char)RGBGetBValue(c);
        }

        hid_send_feature_report(dev, buf, sizeof(buf));
    }
}

void HYTEChimeraKM7Controller::SetHardwareMode(
    unsigned char   mode,
    unsigned char   brightness,
    unsigned char   speed,
    RGBColor        color
)
{
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev == nullptr)
    {
        return;
    }

    if(brightness > HYTE_CHIMERA_KM7_BRIGHTNESS_MAX)
    {
        brightness = HYTE_CHIMERA_KM7_BRIGHTNESS_MAX;
    }
    if(speed > HYTE_CHIMERA_KM7_SPEED_MAX)
    {
        speed = HYTE_CHIMERA_KM7_SPEED_MAX;
    }

    last_speed          = speed;
    last_static_color   = color;
    direct_active       = false;

    unsigned char preset_idx = FindNearestPresetIndex(color);
    unsigned char buf[HYTE_CHIMERA_KM7_REPORT_SIZE];

    if(is_gpl_firmware)
    {
        ClearSpotlightLocked();

        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_GPL_SET_RGB;
        buf[2] = mode;
        buf[3] = brightness;
        buf[4] = speed;
        buf[5] = (unsigned char)RGBGetRValue(color);
        buf[6] = (unsigned char)RGBGetGValue(color);
        buf[7] = (unsigned char)RGBGetBValue(color);
        buf[8] = preset_idx;
        buf[9] = 0x00; /* Explicit save handled via SaveToFlash() */

        hid_send_feature_report(dev, buf, sizeof(buf));
    }
    else
    {
        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_SW_MODE;
        buf[2] = HYTE_CHIMERA_KM7_SUB_SW_MODE;
        buf[3] = 0x01; /* 1 = Hardware effect engine */
        hid_send_feature_report(dev, buf, sizeof(buf));

        if(mode <= HYTE_CHIMERA_KM7_MODE_CUSTOM)
        {
            memset(buf, 0x00, sizeof(buf));
            buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
            buf[1] = HYTE_CHIMERA_KM7_CMD_REG_WRITE;
            buf[2] = 0x0C;
            buf[3] = mode;
            hid_send_feature_report(dev, buf, sizeof(buf));
        }

        memset(buf, 0x00, sizeof(buf));
        buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
        buf[1] = HYTE_CHIMERA_KM7_CMD_REG_WRITE;
        buf[2] = 0x0B;
        buf[3] = preset_idx;
        hid_send_feature_report(dev, buf, sizeof(buf));
    }
}

void HYTEChimeraKM7Controller::SaveToFlash()
{
    std::lock_guard<std::mutex> lock(io_mutex);
    if(dev == nullptr || !is_gpl_firmware)
    {
        return;
    }

    unsigned char buf[HYTE_CHIMERA_KM7_REPORT_SIZE];
    memset(buf, 0x00, sizeof(buf));
    buf[0] = HYTE_CHIMERA_KM7_REPORT_ID;
    buf[1] = HYTE_CHIMERA_KM7_CMD_GPL_FLASH_OP;
    buf[2] = HYTE_CHIMERA_KM7_FLASH_SAVE_ALL;
    buf[3] = 0x00;

    hid_send_feature_report(dev, buf, sizeof(buf));
}
