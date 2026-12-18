// SPDX-License-Identifier: GPL-2.0-or-later
package org.citra.citra_emu.utils

import android.app.Activity
import android.util.AtomicFile
import java.io.File
import java.net.URL
import java.security.MessageDigest

internal object ReMaskedHighRefresh {
    const val setting = "native_120fps"
    private const val revision = "b4888ba34c3a467da1d7a93e68283dd5f1605312"
    private const val base = "https://raw.githubusercontent.com/rfandango/azahar-rf/"
    private const val asset = "/src/android/app/src/main/assets/bundled_mods/0004000000125500/fps120/code_pr.ips"
    private const val digest = "71512d1dc4406a36a51727e98eecdce52dcc73d4237c6c4f22355b2303438229"
    private const val size = 3184

    @Suppress("DEPRECATION")
    fun displayMode(activity: Activity) = activity.windowManager.defaultDisplay.let { display ->
        display.supportedModes.filter {
            it.physicalWidth == display.mode.physicalWidth && it.physicalHeight == display.mode.physicalHeight &&
                kotlin.math.abs(it.refreshRate - 120f) < 1f
        }.minByOrNull { kotlin.math.abs(it.refreshRate - 120f) }
    }

    private fun sha256(bytes: ByteArray) =
        MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    private fun valid(bytes: ByteArray) = bytes.size == size && sha256(bytes) == digest

    // Fetch only the upstream delta on first opt-in. Game code stays on the device.
    fun prepare(root: File) {
        val restoration = File(root, "load/mods/0004000000125500/code.bps")
        check(restoration.length() == 602491L && sha256(restoration.readBytes()) ==
            "0c3b2c6286dcc9a6a6608b4bc567a6cb1a3fa68415a9875012aea0a29ef9312a") {
            "120 FPS needs the USA Rev 1 ReMasked setup. Run Choose ROM first."
        }
        val target = File(root, "config/mm3d-local/rf-120.ips")
        if (target.length() == size.toLong() && valid(target.readBytes())) return
        val connection = URL(base + revision + asset).openConnection().apply {
            connectTimeout = 10000
            readTimeout = 15000
        }
        val bytes = ByteArray(size)
        connection.getInputStream().use { stream ->
            java.io.DataInputStream(stream).readFully(bytes)
            check(stream.read() == -1 && valid(bytes)) { "The RF timing patch did not pass verification." }
        }
        val file = AtomicFile(target)
        val output = file.startWrite()
        try {
            output.write(bytes)
            file.finishWrite(output)
        } catch (e: Exception) {
            file.failWrite(output)
            throw e
        }
    }
}
