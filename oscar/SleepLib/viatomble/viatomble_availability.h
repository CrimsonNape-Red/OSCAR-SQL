/* Viatom BLE availability check
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef VIATOMBLE_AVAILABILITY_H
#define VIATOMBLE_AVAILABILITY_H

#include <QString>
#include <QtGlobal>

namespace ViatomBle {

enum class Availability {
    Available,
    NotBuilt,      // this build of OSCAR has no Qt Bluetooth
    NoAdapter,
    NoLowEnergy,   // the adapter is older than Bluetooth 4.0
    PoweredOff,
};

//! Whether Bluetooth LE can be used right now. Cheap enough to call when a menu opens.
Availability availability();

/*! Whether an adapter with these link manager features (Bluetooth Core, page 0: 8 bytes,
 *  the first in the lowest bits) has Bluetooth LE. True when it can't be told (no features
 *  reported), so that Bluetooth is only refused to adapters known not to have it. */
bool hasLowEnergy(quint64 lmpFeatures);

/*! The address of the adapter to use when the computer has several and the system's first
 *  one may be the wrong one (Linux); empty to leave it to the system. */
QString chosenAdapter();

//! Why the BLE import is unavailable, for a tooltip; empty when it is available.
QString availabilityReason(Availability a);

} // namespace ViatomBle

#endif // VIATOMBLE_AVAILABILITY_H
