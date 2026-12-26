/* Viatom BLE availability check
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <QCoreApplication>

#ifdef OSCAR_HAVE_BLUETOOTH
#include <QBluetoothLocalDevice>
#include <QPointer>
#include <QDebug>
#if defined(Q_OS_LINUX)
#include <cstring>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <bthdef.h>
#include <bthioctl.h>
#include <vector>
#endif
#endif

#include "viatomble_availability.h"

namespace ViatomBle {

bool hasLowEnergy(quint64 lmpFeatures)
{
    return lmpFeatures == 0 || ((lmpFeatures >> 38) & 1);   // "LE Supported (Controller)"
}

#if defined(OSCAR_HAVE_BLUETOOTH) && !defined(Q_OS_MACOS)
// The adapter's link manager features, or 0 if the system doesn't tell. Qt has no call for it.
#if defined(Q_OS_LINUX)
static quint64 lmpFeatures(const QBluetoothAddress &address)
{
    // The kernel's struct hci_dev_info and HCIGETDEVINFO, declared here so that building
    // doesn't need BlueZ's headers. Asking needs no special rights.
    struct HciDevInfo {
        quint16 id;
        char name[8];
        quint8 address[6];   // lowest byte first
        quint32 flags;
        quint8 type;
        quint8 features[8];
        quint32 packetType, linkPolicy, linkMode;
        quint16 aclMtu, aclPackets, scoMtu, scoPackets;
        quint32 stats[10];
    };
    const unsigned long GET_DEV_INFO = _IOR('H', 211, int);
    const int BTPROTO_HCI_ = 1;
    const int MAX_ADAPTERS = 16;

    const int fd = ::socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI_);
    if (fd < 0) {
        return 0;
    }
    quint64 features = 0;
    for (int i = 0; i < MAX_ADAPTERS; i++) {
        HciDevInfo info;
        std::memset(&info, 0, sizeof(info));
        info.id = quint16(i);
        if (::ioctl(fd, GET_DEV_INFO, &info) < 0) {
            continue;
        }
        quint64 a = 0;
        for (int b = 5; b >= 0; b--) {
            a = (a << 8) | info.address[b];
        }
        if (a == address.toUInt64()) {
            for (int b = 7; b >= 0; b--) {
                features = (features << 8) | info.features[b];
            }
            break;
        }
    }
    ::close(fd);
    return features;
}
#elif defined(Q_OS_WIN)
static quint64 lmpFeatures(const QBluetoothAddress &)
{
    // Windows uses one Bluetooth radio at a time, so the first that answers is it.
    static const GUID BTHPORT = { 0x0850302a, 0xb344, 0x4fda, { 0x9b, 0xe9, 0x90, 0x57, 0x6b, 0x8d, 0x46, 0xf0 } };
    const HDEVINFO set = SetupDiGetClassDevsW(&BTHPORT, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) {
        return 0;
    }
    quint64 features = 0;
    SP_DEVICE_INTERFACE_DATA iface;
    iface.cbSize = sizeof(iface);
    for (DWORD i = 0; features == 0 && SetupDiEnumDeviceInterfaces(set, nullptr, &BTHPORT, i, &iface); i++) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &size, nullptr);
        if (size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
            continue;
        }
        std::vector<BYTE> buffer(size);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, size, nullptr, nullptr)) {
            continue;
        }
        const HANDLE radio = CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                         OPEN_EXISTING, 0, nullptr);
        if (radio == INVALID_HANDLE_VALUE) {
            continue;
        }
        BTH_LOCAL_RADIO_INFO info;
        ZeroMemory(&info, sizeof(info));
        DWORD got = 0;
        if (DeviceIoControl(radio, IOCTL_BTH_GET_LOCAL_INFO, nullptr, 0, &info, sizeof(info), &got, nullptr)
                && got >= sizeof(info)) {
            features = info.radioInfo.lmpSupportedFeatures;
        }
        CloseHandle(radio);
    }
    SetupDiDestroyDeviceInfoList(set);
    return features;
}
#else
static quint64 lmpFeatures(const QBluetoothAddress &)
{
    return 0;
}
#endif

// The adapter is looked up once and then followed through its signals, so asking again
// doesn't query Bluetooth each time. A missing adapter, or a better one than an adapter
// without Bluetooth LE, is looked for again on each call.
static QPointer<QBluetoothLocalDevice> s_adapter;
static QBluetoothLocalDevice::HostMode s_hostMode = QBluetoothLocalDevice::HostPoweredOff;
static bool s_lowEnergy = true;
static bool s_several = false;

static void findAdapter()
{
    const QList<QBluetoothHostInfo> adapters = QBluetoothLocalDevice::allDevices();
    if (adapters.isEmpty()) {
        return;
    }
    // The first with Bluetooth LE that is on, else the first with Bluetooth LE, else the first:
    // an old built-in adapter must not hide a newer one on USB.
    QBluetoothLocalDevice *best = nullptr;
    int bestRank = -1;
    for (const QBluetoothHostInfo &host : adapters) {
        auto *adapter = new QBluetoothLocalDevice(host.address(), QCoreApplication::instance());
        const int rank = !adapter->isValid() ? -1
                       : !hasLowEnergy(lmpFeatures(host.address())) ? 0
                       : adapter->hostMode() == QBluetoothLocalDevice::HostPoweredOff ? 1 : 2;
        if (rank > bestRank) {
            delete best;
            best = adapter;
            bestRank = rank;
        } else {
            delete adapter;
        }
    }
    s_several = adapters.size() > 1;
    if (!best) {
        return;
    }
    if (s_adapter && s_adapter->address() == best->address()) {
        delete best;   // still the same one
        return;
    }
    delete s_adapter;
    s_adapter = best;
    s_hostMode = best->hostMode();
    s_lowEnergy = bestRank > 0;
    qDebug().noquote() << "ViatomBle: Bluetooth adapter" << best->address().toString() << "of" << adapters.size()
                       << "features" << QString::number(lmpFeatures(best->address()), 16)
                       << (s_lowEnergy ? "" : "- no Bluetooth LE");
    QObject::connect(best, &QBluetoothLocalDevice::hostModeStateChanged, best,
                     [best](QBluetoothLocalDevice::HostMode mode) {
        s_hostMode = mode;
        s_lowEnergy = hasLowEnergy(lmpFeatures(best->address()));   // can be unknown while it is off
    });
}
#endif

Availability availability()
{
#ifndef OSCAR_HAVE_BLUETOOTH
    return Availability::NotBuilt;
#elif defined(Q_OS_MACOS)
    // Any adapter query on macOS asks the user for Bluetooth permission, which shouldn't
    // happen just because a menu was opened. Macs have Bluetooth; the scan asks for
    // permission and reports it if Bluetooth is off.
    return Availability::Available;
#else
    if (s_adapter && !s_adapter->isValid()) {
        delete s_adapter;   // unplugged
    }
    if (!s_adapter || !s_lowEnergy) {
        findAdapter();
        if (!s_adapter) {
            return Availability::NoAdapter;
        }
    }
    if (!s_lowEnergy) {
        return Availability::NoLowEnergy;
    }
    return s_hostMode == QBluetoothLocalDevice::HostPoweredOff ? Availability::PoweredOff
                                                                : Availability::Available;
#endif
}

QString chosenAdapter()
{
#if defined(OSCAR_HAVE_BLUETOOTH) && defined(Q_OS_LINUX)
    if (availability() == Availability::Available && s_several && s_adapter) {
        return s_adapter->address().toString();
    }
#endif
    return QString();
}

QString availabilityReason(Availability a)
{
    switch (a) {
    case Availability::Available:
        return QString();
    case Availability::NotBuilt:
        return QCoreApplication::translate("ViatomBle", "This build of OSCAR has no Bluetooth support");
    case Availability::NoAdapter:
        return QCoreApplication::translate("ViatomBle", "No Bluetooth adapter found");
    case Availability::NoLowEnergy:
        return QCoreApplication::translate("ViatomBle", "This computer's Bluetooth is too old for oximeters, "
                                           "which need Bluetooth 4.0 (Low Energy) or later. A newer Bluetooth USB "
                                           "adapter would work");
    case Availability::PoweredOff:
        return QCoreApplication::translate("ViatomBle", "Bluetooth is turned off");
    }
    return QString();
}

} // namespace ViatomBle
