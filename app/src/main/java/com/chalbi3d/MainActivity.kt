package com.chalbi3d

import android.os.Bundle
import android.os.PowerManager
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import com.chalbi3d.ui.StudioModel
import com.chalbi3d.ui.ViewportScreen

class MainActivity : ComponentActivity() {
    private val model: StudioModel by viewModels()
    private val thermal = PowerManager.OnThermalStatusChangedListener { model.onHeat(it) }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val dark = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT)
        enableEdgeToEdge(dark, dark)
        setContent { ViewportScreen(model) }
    }

    override fun onStart() {
        super.onStart()
        getSystemService(PowerManager::class.java).addThermalStatusListener(mainExecutor, thermal)
        model.onForeground(true)
    }

    override fun onStop() {
        getSystemService(PowerManager::class.java).removeThermalStatusListener(thermal)
        model.onForeground(false)
        super.onStop()
    }

    /** A long render shouldn't be cut short by the screen timing out. */
    fun keepScreenOn(on: Boolean) =
        if (on) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) else window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
}
