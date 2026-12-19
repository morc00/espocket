#pragma once

#include "device.h"
#include "targets.h"

#if defined(PLATFORM_ESP32) && defined(TARGET_TX)

#include "crsf_protocol.h"

/*
 * ESP-NOW as a second protocol of the TX module.
 *
 * The module runs either ExpressLRS or ESP-NOW. The choice is made in the RF Link script on the
 * handset, is stored in flash and is only read at boot. Changing it always reboots the module, so
 * there is no way for a model change or a lost link to stop a running ExpressLRS transmitter.
 *
 * Everything in here must be called from the loop core.
 */
namespace EspNowLink
{
    constexpr uint8_t MENU_FIELD_ID = 0xE5;
    constexpr uint8_t MAX_PHRASE = 32;

    // The handset connected. Returns true if ESP-NOW is selected, ExpressLRS must not start then.
    bool takeOver();

    // The handset told us the Receiver number of the model
    void setModel(uint8_t modelId);

    void handleMenuRequest(const crsf_ext_header_t *message);

    // Stop using WiFi so that WiFi update or BLE can take over
    void stop();
}

extern device_t EspNow_device;

#endif
