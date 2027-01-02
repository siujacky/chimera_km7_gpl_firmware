/*---------------------------------------------------------*\
| RGBController_HYTEChimeraKM7.h                            |
|                                                           |
|   RGBController for iBUYPOWER / HYTE Chimera KM7 keyboard |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include "HYTEChimeraKM7Controller.h"
#include "RGBController.h"

class RGBController_HYTEChimeraKM7 : public RGBController
{
public:
    RGBController_HYTEChimeraKM7(HYTEChimeraKM7Controller* controller_ptr);
    ~RGBController_HYTEChimeraKM7();

    void        SetupZones();

    void        DeviceUpdateLEDs();
    void        DeviceUpdateZoneLEDs(int zone);
    void        DeviceUpdateSingleLED(int led);

    void        DeviceUpdateMode();
    void        DeviceSaveMode();

private:
    HYTEChimeraKM7Controller*   controller;
};
