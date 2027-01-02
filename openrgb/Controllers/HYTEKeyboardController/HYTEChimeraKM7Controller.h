/*---------------------------------------------------------*\
| HYTEChimeraKM7Controller.h                                |
|                                                           |
|   Driver for iBUYPOWER / HYTE Chimera KM7 keyboard        |
|   (USB VID:PID 0x3402:0x0301, Sino Wealth SH68F903A)      |
|   Supports both Stock OEM and GPLv3 v2.4+ / v2.5+ FW      |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <mutex>
#include <string>
#include <hidapi.h>
#include "RGBController.h"

#define HYTE_CHIMERA_KM7_REPORT_ID          0x08
#define HYTE_CHIMERA_KM7_REPORT_SIZE        33
#define HYTE_CHIMERA_KM7_ZONES              24

#define HYTE_CHIMERA_KM7_SIG_BYTE1          0x8D
#define HYTE_CHIMERA_KM7_SIG_BYTE2          0xF8

/*---------------------------------------------------------*\
| Stock / HYTE Nexus Feature Report 0x08 Commands           |
\*---------------------------------------------------------*/
#define HYTE_CHIMERA_KM7_CMD_ZONE_STREAM    0x08
#define HYTE_CHIMERA_KM7_SUB_ZONE_STREAM    0xF8
#define HYTE_CHIMERA_KM7_CMD_SW_MODE        0x09
#define HYTE_CHIMERA_KM7_SUB_SW_MODE        0xF9
#define HYTE_CHIMERA_KM7_CMD_REG_WRITE      0x0D

/*---------------------------------------------------------*\
| GPLv3 Extended Feature Report 0x08 Commands               |
\*---------------------------------------------------------*/
#define HYTE_CHIMERA_KM7_CMD_GPL_SET_RGB    0xA0
#define HYTE_CHIMERA_KM7_CMD_GPL_SET_ZONE   0xA1
#define HYTE_CHIMERA_KM7_CMD_GPL_READ_ZONES 0xA2
#define HYTE_CHIMERA_KM7_CMD_GPL_FLASH_OP   0xB2

#define HYTE_CHIMERA_KM7_SPOT_EXIT          0x03
#define HYTE_CHIMERA_KM7_FLASH_SAVE_ALL     0x01

#define HYTE_CHIMERA_KM7_FLAG_GPL_FW        0x80

enum
{
    HYTE_CHIMERA_KM7_MODE_OFF               = 0x00,
    HYTE_CHIMERA_KM7_MODE_WAVE              = 0x01,
    HYTE_CHIMERA_KM7_MODE_STATIC            = 0x02,
    HYTE_CHIMERA_KM7_MODE_BREATHE           = 0x03,
    HYTE_CHIMERA_KM7_MODE_SPECTRUM          = 0x04,
    HYTE_CHIMERA_KM7_MODE_CUSTOM            = 0x05,
    HYTE_CHIMERA_KM7_MODE_RIPPLE            = 0x06,
    HYTE_CHIMERA_KM7_MODE_HEATMAP           = 0x07,
    HYTE_CHIMERA_KM7_MODE_DIRECT            = 0xFF
};

enum
{
    HYTE_CHIMERA_KM7_BRIGHTNESS_MIN         = 0,
    HYTE_CHIMERA_KM7_BRIGHTNESS_DIRECT_MIN  = 1,
    HYTE_CHIMERA_KM7_BRIGHTNESS_MAX         = 4,
    HYTE_CHIMERA_KM7_SPEED_MIN              = 0,
    HYTE_CHIMERA_KM7_SPEED_MAX              = 4
};

class HYTEChimeraKM7Controller
{
public:
    HYTEChimeraKM7Controller(
        hid_device*         dev_handle,
        const char*         path,
        const std::string&  dev_name,
        const unsigned char info_buf[HYTE_CHIMERA_KM7_REPORT_SIZE]
    );
    ~HYTEChimeraKM7Controller();

    static bool     IsPathClaimed(const char* path);
    static bool     ProbeAndClaim(
                        hid_device*     dev_handle,
                        const char*     path,
                        unsigned char   info_buf[HYTE_CHIMERA_KM7_REPORT_SIZE]
                    );
    static void     ReleaseClaimedPath(const std::string& path);

    std::string     GetDeviceLocation() const;
    std::string     GetDeviceName() const;
    std::string     GetFirmwareVersion() const;
    std::string     GetSerialString() const;
    bool            IsGPLFirmware() const;

    unsigned char   GetInitialMode() const;
    unsigned char   GetInitialBrightness() const;
    unsigned char   GetInitialSpeed() const;
    RGBColor        GetInitialStaticColor() const;
    void            GetInitialZoneColors(RGBColor out_colors[HYTE_CHIMERA_KM7_ZONES]) const;

    void            EnterDirectMode(unsigned char brightness);
    void            SendZoneColors(const RGBColor* zone_colors);
    void            SetHardwareMode(
                        unsigned char   mode,
                        unsigned char   brightness,
                        unsigned char   speed,
                        RGBColor        color
                    );
    void            SaveToFlash();

private:
    hid_device*     dev;
    std::string     raw_path;
    std::string     location;
    std::string     name;
    std::string     version;
    std::string     serial;
    bool            is_gpl_firmware;
    bool            direct_active;

    unsigned char   initial_mode;
    unsigned char   initial_brightness;
    unsigned char   initial_speed;
    unsigned char   last_speed;
    RGBColor        initial_static_color;
    RGBColor        last_static_color;
    RGBColor        initial_zone_colors[HYTE_CHIMERA_KM7_ZONES];

    std::mutex      io_mutex;

    void            ClearSpotlightLocked();
    bool            ReadZonesLocked(RGBColor out_colors[HYTE_CHIMERA_KM7_ZONES]);
    static unsigned char FindNearestPresetIndex(RGBColor color);
};
