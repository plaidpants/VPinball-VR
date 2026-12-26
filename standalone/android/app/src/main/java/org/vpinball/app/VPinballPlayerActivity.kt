package org.vpinball.app

import android.hardware.usb.UsbManager
import android.os.Bundle
import android.view.InputDevice
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.libsdl.app.SDLActivity
import org.vpinball.app.jni.VPinballLogLevel

class VPinballPlayerActivity : SDLActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        if (BuildConfig.IS_VR) {
            VPinballManager.vpinballJNI.VPinballInitOpenXR(this)
        }

        VPinballManager.setPlayerActivity(this)

        logInputDevices()

        CoroutineScope(Dispatchers.IO).launch {
            delay(2000)
            VPinballManager.play()
        }
    }

    /** Helps to support new controllers: what they are, in each of their modes. */
    private fun logInputDevices() {
        try {
            val usb = getSystemService(USB_SERVICE) as UsbManager
            for (device in usb.deviceList.values) {
                VPinballManager.log(
                    VPinballLogLevel.INFO,
                    "USB device '${device.productName}' by '${device.manufacturerName}', id %04x:%04x, ${device.interfaceCount} interfaces".format(device.vendorId, device.productId),
                )
            }
            for (device in InputDevice.getDeviceIds().toList().mapNotNull { InputDevice.getDevice(it) }.filter { it.isExternal }) {
                VPinballManager.log(VPinballLogLevel.INFO, "Input device '${device.name}', id %04x:%04x, sources %x".format(device.vendorId, device.productId, device.sources))
            }
        } catch (e: Exception) {
            VPinballManager.log(VPinballLogLevel.WARN, "Failed to list the input devices: $e")
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            setWindowStyle(true)
        }
    }

    override fun onDestroy() {
        VPinballManager.setPlayerActivity(null)
        super.onDestroy()
    }

    override fun finish() {
        super.finish()
        overridePendingTransition(android.R.anim.fade_in, android.R.anim.fade_out)
    }

    @Suppress("DEPRECATION")
    override fun onBackPressed() {
        VPinballManager.stop()
        finish()
    }

    override fun getLibraries(): Array<String> = arrayOf("vpinball")
}
