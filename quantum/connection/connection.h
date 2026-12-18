// Copyright 2025 QMK
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>

#include "compiler_support.h"
#include "util.h"

/**
 * \enum connection_host_t
 *
 * An enumeration of the possible hosts.
 */
typedef enum connection_host_t {
    CONNECTION_HOST_AUTO,

    CONNECTION_HOST_NONE,
    CONNECTION_HOST_USB,
    CONNECTION_HOST_BLUETOOTH,
    CONNECTION_HOST_2P4GHZ
} connection_host_t;

/**
 * \union connection_config_t
 *
 * Configuration structure for the connection subsystem.
 */
typedef union connection_config_t {
    uint8_t           raw;
    connection_host_t desired_host : 8;
} PACKED connection_config_t;

STATIC_ASSERT(sizeof(connection_config_t) == sizeof(uint8_t), "Connection EECONFIG out of spec.");

/**
 * \brief Initialize the subsystem.
 *
 * This function must be called only once, before any of the below functions can be called.
 */
void connection_init(void);

/**
 * \brief Get currently configured host. Does not resolve 'CONNECTION_HOST_AUTO'.
 *
 * \return 'connection_host_t' of the configured host.
 */
connection_host_t connection_get_host_raw(void);

/**
 * \brief Resolve the active host from live link state (USB first, then Bluetooth),
 * ignoring the configured host.
 *
 * \return 'connection_host_t' currently detected; CONNECTION_HOST_NONE if no link is up.
 */
connection_host_t connection_auto_detect_host(void);

/**
 * \brief Get the active host: the configured host, resolving 'CONNECTION_HOST_AUTO'
 * via 'connection_auto_detect_host()'. Fires 'connection_active_host_changed()'
 * (de-duplicated) when the resolved host changes.
 *
 * \return 'connection_host_t' of the active host.
 */
connection_host_t connection_get_host(void);

/**
 * \brief Get current host. New state is not written to EEPROM.
 *
 * \param host The host to configure.
 */
void connection_set_host_noeeprom(connection_host_t host);

/**
 * \brief Get current host.
 *
 * \param host The host to configure.
 */
void connection_set_host(connection_host_t host);

/**
 * \brief Move to the next potential host. New state is not written to EEPROM.
 *
 */
void connection_next_host_noeeprom(void);

/**
 * \brief Move to the next potential host.
 *
 */
void connection_next_host(void);

/**
 * \brief Move to the previous potential host. New state is not written to EEPROM.
 *
 */
void connection_prev_host_noeeprom(void);

/**
 * \brief Move to the previous potential host.
 *
 */
void connection_prev_host(void);

/**
 * \brief user hook called when changing configured host
 *
 */
void connection_host_changed_user(connection_host_t host);

/**
 * \brief keyboard hook called when changing configured host
 *
 */
void connection_host_changed_kb(connection_host_t host);

/**
 * \brief Hook called when the active (resolved) host changes.
 *
 * Unlike connection_host_changed_user()/connection_host_changed_kb(),
 * which fire only on configured-host changes, this also fires when
 * auto-detection resolves a different host (e.g. USB plugged in or
 * unplugged under CONNECTION_HOST_AUTO). De-duplicated: fires only on
 * an actual change. Runs in main-loop context, never in ISR; keep
 * implementations lightweight (no blocking calls, no EEPROM/flash).
 *
 * \param host The new active host; never CONNECTION_HOST_AUTO.
 */
void connection_active_host_changed(connection_host_t host);
