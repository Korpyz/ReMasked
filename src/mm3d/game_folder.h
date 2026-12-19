// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <QStandardPaths>
#include "mm3d/desktop_storage.h"
#include "mm3d/rom_region.h"

namespace MM3D::GameFolder {
inline constexpr auto Hash = "9c756279e3ec00bb9009f92ca2e7b9ec8b1fcdfcd9de057658b209caa24323da";
inline constexpr auto EuropeanHash = "a26108ef34b49df421cca20eda1b4f38f596ebef9ac6b9c70a64245be055a722";
inline const char* ExpectedHash() {
    return RomRegion::EuropeanPreview() ? EuropeanHash : Hash;
}
inline QString LegacyRoot() {
    // AppImage mounts its executable read-only; use the folder holding the image.
    const auto appimage = qEnvironmentVariable("APPIMAGE");
#ifdef Q_OS_MACOS
    // The executable is inside Majora ReMasked.app/Contents/MacOS; portable data and
    // the user's game belong beside the app, outside its signed contents.
    QDir bundle(QCoreApplication::applicationDirPath());
    if (bundle.dirName() == QStringLiteral("MacOS") && bundle.cdUp() &&
        bundle.dirName() == QStringLiteral("Contents") && bundle.cdUp() &&
        bundle.dirName().endsWith(QStringLiteral(".app")) && bundle.cdUp())
        return bundle.absolutePath();
#endif
    return appimage.isEmpty() ? QCoreApplication::applicationDirPath()
                              : QFileInfo(appimage).absolutePath();
}
inline QString PackageRoot() {
#ifdef Q_OS_MACOS
    const auto embedded=QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("../Resources"));
    if (QFileInfo::exists(embedded+QStringLiteral("/tools/mm3d/graphical_setup.py"))) return embedded;
#endif
    return LegacyRoot();
}
inline QString RootFor(bool european) {
#ifdef Q_OS_MACOS
    if (european)
        return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
               QStringLiteral("/Majora ReMasked EUR Preview");
    // Keep the established data directory across display-name changes.
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+QStringLiteral("/DekUI Fork");
#else
    if (european)
        return LegacyRoot() + QStringLiteral("/Majora ReMasked EUR Preview");
    return LegacyRoot();
#endif
}
inline QString Root() { return RootFor(RomRegion::EuropeanPreview()); }
inline QString RegionSelection() { return RootFor(false) + QStringLiteral("/cartridge-region"); }
inline QString InitializeStorage() {
    QFile region(RegionSelection());
    RomRegion::SetEuropeanPreview(region.open(QIODevice::ReadOnly) && region.read(3) == "EUR");
    if (RomRegion::EuropeanPreview()) {
        if (QFileInfo(Root()).isSymLink() || QFileInfo(Root() + QStringLiteral("/user")).isSymLink() ||
            !QDir().mkpath(Root()))
            return QStringLiteral("The separate EUR preview data folder could not be opened.");
        return {};
    }
#ifdef Q_OS_MACOS
    return DesktopStorage::Migrate(LegacyRoot(),Root());
#else
    return {};
#endif
}
inline QString FindRom(const QString& root) {
    QFile selection(root+QStringLiteral("/desktop-settings.json"));
    if(selection.open(QIODevice::ReadOnly)) {
        const auto chosen=QJsonDocument::fromJson(selection.readAll()).object().value(QStringLiteral("mm_rom")).toString();
        if(!chosen.isEmpty())return QFileInfo(chosen).isFile()?chosen:QString{};
    }
    QStringList candidates;
    for (const auto& file : QDir(root).entryInfoList(QDir::Files, QDir::Name)) {
        const auto suffix=file.suffix().toLower();
        if(suffix==QStringLiteral("cci") || suffix==QStringLiteral("3ds"))
            candidates.push_back(file.absoluteFilePath());
    }
    if(candidates.size()==1)return candidates.front();
    if(!candidates.empty())return {}; // Never silently choose between games.
    // Preserve existing portable installations without moving their game/saves.
    const auto legacy=root+QStringLiteral("/game/mm3d.cci");
    return QFileInfo(legacy).isFile()?legacy:QString{};
}
inline QString Rom() {
    const auto chosen=FindRom(Root());
#ifdef Q_OS_MACOS
    if(chosen.isEmpty()&&!RomRegion::EuropeanPreview()&&
       !QFileInfo::exists(Root()+QStringLiteral("/desktop-settings.json")))
        return FindRom(LegacyRoot());
#endif
    return chosen;
}
inline QString MissingGameMessage() {
    return QStringLiteral("Select a decrypted USA Rev 1 or European Rev 1 cartridge dump (.3ds or .cci).");
}
inline QString DiagnoseCartridge(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return MissingGameMessage();
    const auto header = file.read(512);
    if (header.size() != 512 || header.mid(0x100, 4) != "NCSD")
        return QStringLiteral("Unsupported game container. Choose a decrypted .3ds or .cci cartridge dump (not a .cia or .zip).");
    const auto word = [&](int at) { return qFromLittleEndian<quint32>(header.constData() + at); };
    const quint64 base = quint64(word(0x120)) * 512, size = quint64(word(0x124)) * 512;
    if (base < 512 || size < 0x400 || base + size > quint64(file.size()) || !file.seek(base))
        return QStringLiteral("Unsupported or incomplete game dump.");
    const auto ncch = file.read(0x210);
    if (ncch.size() < 0x210 || ncch.mid(0x100, 4) != "NCCH")
        return QStringLiteral("Invalid game partition (missing NCCH header).");
    const quint64 program_id = qFromLittleEndian<quint64>(ncch.constData() + 0x118);
    if (program_id != RomRegion::USA && program_id != RomRegion::EUR) {
        if (program_id == 0x00040000000C5500ULL)
            return QStringLiteral("Found Majora's Mask 3D Japanese edition — a decrypted USA Rev 1 or European Rev 1 cartridge dump is required.");
        return QStringLiteral("Found Title ID %1 — a decrypted USA Rev 1 or European Rev 1 Majora's Mask 3D cartridge dump is required.")
            .arg(program_id, 16, 16, QLatin1Char('0')).toUpper();
    }
    if ((static_cast<unsigned char>(ncch[0x18f]) & 4U) == 0U)
        return QStringLiteral("This dump is still encrypted. Decrypt it on your 3DS with GodMode9 or a desktop decryptor with 7.x keys.");
    const auto ncch32 = [&](int at) { return qFromLittleEndian<quint32>(ncch.constData() + at); };
    const quint64 romfs_off = quint64(ncch32(0x1b0)) * 512;
    const quint64 romfs_len = quint64(ncch32(0x1b4)) * 512;
    if (romfs_off >= 0x200 && romfs_len >= 0x1000 && romfs_off + 4 <= size && file.seek(base + romfs_off)) {
        if (file.read(4) != "IVFC")
            return QStringLiteral("Partition 0 is still encrypted (RomFS IVFC header is unreadable). Decrypt it on your 3DS with GodMode9 or a desktop 7.x decryptor.");
    }
    const quint16 remaster = qFromLittleEndian<quint16>(ncch.constData() + 0x20e);
    if (remaster == 0)
        return QStringLiteral("Found base version (Rev 0) — decrypted Rev 1 (1.1) is required.");
    return {};
}
inline std::uint64_t CartridgeTitle(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return 0;
    const auto ncsd = file.read(512);
    if (ncsd.size() != 512 || ncsd.mid(0x100, 4) != "NCSD") return 0;
    const auto offset = qint64(qFromLittleEndian<quint32>(ncsd.constData() + 0x120)) * 512;
    if (offset < 512 || !file.seek(offset)) return 0;
    const auto ncch = file.read(512);
    if (ncch.size() != 512 || ncch.mid(0x100, 4) != "NCCH") return 0;
    return qFromLittleEndian<quint64>(ncch.constData() + 0x118);
}
inline QString User() { return Root() + QStringLiteral("/user/"); }
inline QString ValidateSetup(const QString& user) {
    QFile ready(QDir(user).filePath(QStringLiteral("setup/ready.json")));
    if(!ready.open(QIODevice::ReadOnly)) return QStringLiteral("Game setup is incomplete. Preserve your user folder and saves, then try a fresh application folder.");
    const auto setup=QJsonDocument::fromJson(ready.readAll()).object();
    if(setup[QStringLiteral("version")].toInt()!=1 ||
       setup[QStringLiteral("rom_sha256")].toString()!=QString::fromLatin1(ExpectedHash()) ||
       (RomRegion::EuropeanPreview() &&
        setup[QStringLiteral("program_id")].toString()!=QStringLiteral("0004000000125600")))
        return QStringLiteral("Game setup is incompatible. Keep your saves and prepare a new application folder.");
    if(setup[QStringLiteral("resource_version")].toInt()!=2 ||
       setup[QStringLiteral("layout_version")].toInt()!=2 ||
       QFileInfo::exists(QDir(user).filePath(QStringLiteral("setup/resource-upgrade-pending"))))
        return QStringLiteral("Game resource upgrade is incomplete. Close Majora ReMasked and launch again to retry. Preserve your user folder and its upgrade backups.");
    return {};
}
inline QString Validate() {
    QFile file(Rom());
    if (!file.open(QIODevice::ReadOnly))
        return MissingGameMessage();
    const auto header = file.read(512);
    if (header.size()!=512 || header.mid(0x100,4)!="NCSD") return QStringLiteral("Unsupported game container.");
    const auto word = [&](int at) { return qFromLittleEndian<quint32>(header.constData()+at); };
    const quint64 base=quint64(word(0x120))*512, size=quint64(word(0x124))*512;
    const quint64 expected_size = RomRegion::EuropeanPreview() ? 668647424 : 654643200;
    const QString expected_label = RomRegion::EuropeanPreview()
        ? QStringLiteral("European Rev 1") : QStringLiteral("USA Rev 1");
    if(base<512 || size<0x400 || base+size>quint64(file.size()) || !file.seek(base))
        return QStringLiteral("Unsupported or incomplete game dump.");
    const auto ncch = file.read(0x210);
    if (ncch.size() < 0x210 || ncch.mid(0x100, 4) != "NCCH")
        return QStringLiteral("Invalid game partition (missing NCCH header).");
    const auto ncch32 = [&](int at) { return qFromLittleEndian<quint32>(ncch.constData()+at); };
    const quint64 program_id = qFromLittleEndian<quint64>(ncch.constData()+0x118);
    const quint64 expected_id = RomRegion::EuropeanPreview() ? 0x0004000000125600ULL : 0x0004000000125500ULL;
    if (program_id != expected_id) {
        QString detected = program_id == 0x0004000000125500ULL ? QStringLiteral("Majora's Mask 3D USA")
            : program_id == 0x0004000000125600ULL ? QStringLiteral("Majora's Mask 3D EUR")
            : program_id == 0x00040000000C5500ULL ? QStringLiteral("Majora's Mask 3D JPN")
            : QStringLiteral("Title ID %1").arg(program_id, 16, 16, QLatin1Char('0')).toUpper();
        return QStringLiteral("Found %1 — a decrypted %2 cartridge dump is required.").arg(detected, expected_label);
    }
    if ((static_cast<unsigned char>(ncch[0x18f]) & 4U) == 0U)
        return QStringLiteral("This dump is still encrypted. Decrypt it on your 3DS with GodMode9 or a desktop decryptor with 7.x keys.");
    const quint64 romfs_off = quint64(ncch32(0x1b0)) * 512;
    const quint64 romfs_len = quint64(ncch32(0x1b4)) * 512;
    if (romfs_off >= 0x200 && romfs_len >= 0x1000 && romfs_off + 4 <= size && file.seek(base + romfs_off)) {
        if (file.read(4) != "IVFC")
            return QStringLiteral("Partition 0 is still encrypted (RomFS IVFC header is unreadable). Decrypt it on your 3DS with GodMode9 or a desktop 7.x decryptor.");
    }
    const quint16 remaster = qFromLittleEndian<quint16>(ncch.constData()+0x20e);
    constexpr quint16 expected_remaster = 2;
    if (remaster != expected_remaster) {
        if (remaster == 0)
            return QStringLiteral("Found %1 base version (Rev 0) — decrypted %1 (1.1) is required.").arg(expected_label);
        return QStringLiteral("Unsupported game revision (found remaster %1, expected %2 for %3).")
            .arg(remaster).arg(expected_remaster).arg(expected_label);
    }
    if (size != expected_size || !file.seek(base))
        return QStringLiteral("Unsupported or incomplete %1 dump.").arg(expected_label);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (quint64 remaining=size; remaining;) {
        const auto bytes=file.read(qint64(qMin<quint64>(remaining,1024*1024)));
        if(bytes.isEmpty()) return QStringLiteral("Could not read the game.");
        hash.addData(bytes); remaining-=bytes.size();
    }
    if(hash.result().toHex()!=ExpectedHash())
        return QStringLiteral("Decrypted %1 dump appears modified or corrupted (SHA-256 mismatch). Use a clean, unmodified decrypted dump.").arg(expected_label);
    return ValidateSetup(User());
}
}
