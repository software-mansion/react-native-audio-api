package com.swmansion.audioapi

import com.facebook.react.BaseReactPackage
import com.facebook.react.bridge.NativeModule
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.module.annotations.ReactModuleList
import com.facebook.react.module.model.ReactModuleInfo
import com.facebook.react.module.model.ReactModuleInfoProvider

@ReactModuleList(nativeModules = [AudioAPIModule::class])
class AudioAPIPackage : BaseReactPackage() {
  override fun getModule(
    name: String,
    reactContext: ReactApplicationContext,
  ): NativeModule? = if (name == AudioAPIModule.NAME) AudioAPIModule(reactContext) else null

  override fun getReactModuleInfoProvider(): ReactModuleInfoProvider =
    ReactModuleInfoProvider {
      mapOf(
        AudioAPIModule.NAME to
          ReactModuleInfo(
            AudioAPIModule.NAME,
            AudioAPIModule.NAME,
            canOverrideExistingModule = true,
            needsEagerInit = false,
            isCxxModule = false,
            isTurboModule = BuildConfig.IS_NEW_ARCHITECTURE_ENABLED,
          ),
      )
    }
}
