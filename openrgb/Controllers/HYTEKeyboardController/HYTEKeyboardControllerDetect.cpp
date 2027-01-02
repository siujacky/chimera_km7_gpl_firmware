/*---------------------------------------------------------*\
| HYTEKeyboardControllerDetect.cpp                          |
|                                                           |
|   Detector for HYTE keyboard                              |
|                                                           |
|   Adam Honse (calcprogrammer1@gmail.com)      30 Oct 2024 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <hidapi.h>
#include "DetectionManager.h"
#include "HYTEChimeraKM7Controller.h"
#include "HYTEKeyboardController.h"
#include "RGBController_HYTEChimeraKM7.h"
#include "RGBController_HYTEKeyboard.h"

/*---------------------------------------------------------*\
| HYTE vendor ID                                            |
\*---------------------------------------------------------*/
#define HYTE_VID                                    0x3402

/*---------------------------------------------------------*\
| HYTE keyboard product IDs                                 |
\*---------------------------------------------------------*/
#define HYTE_KEEB_TKL_PID                           0x0300
#define HYTE_CHIMERA_KM7_PID                        0x0301

DetectedControllers DetectHYTEKeyboard(hid_device_info* info, const std::string& name)
{
    DetectedControllers detected_controllers;
    hid_device*         dev;

    dev = hid_open_path(info->path);

    if(dev)
    {
        HYTEKeyboardController*     controller     = new HYTEKeyboardController(dev, info->path, name);
        RGBController_HYTEKeyboard* rgb_controller = new RGBController_HYTEKeyboard(controller);

        detected_controllers.push_back(rgb_controller);
    }

    return(detected_controllers);
}

DetectedControllers DetectHYTEChimeraKM7(hid_device_info* info, const std::string& name)
{
    DetectedControllers detected_controllers;

    if(info == nullptr || info->path == nullptr || HYTEChimeraKM7Controller::IsPathClaimed(info->path))
    {
        return(detected_controllers);
    }

    hid_device* dev = hid_open_path(info->path);

    if(dev)
    {
        unsigned char info_buf[HYTE_CHIMERA_KM7_REPORT_SIZE];

        if(HYTEChimeraKM7Controller::ProbeAndClaim(dev, info->path, info_buf))
        {
            HYTEChimeraKM7Controller*     controller     = new HYTEChimeraKM7Controller(dev, info->path, name, info_buf);
            RGBController_HYTEChimeraKM7* rgb_controller = new RGBController_HYTEChimeraKM7(controller);

            detected_controllers.push_back(rgb_controller);
        }
        else
        {
            hid_close(dev);
        }
    }

    return(detected_controllers);
}

REGISTER_HID_DETECTOR_PU("HYTE Keeb TKL", DetectHYTEKeyboard, HYTE_VID, HYTE_KEEB_TKL_PID, 0xFF11, 0xF0);
REGISTER_HID_DETECTOR_IPU("iBUYPOWER Chimera KM7", DetectHYTEChimeraKM7, HYTE_VID, HYTE_CHIMERA_KM7_PID, 1, 0xFF00, 0x0001);
