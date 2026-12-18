#
# Copyright (C) 2011 The Android Open-Source Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#

# Definitions shared by every tuna product.

DEVICE_FOLDER := device/samsung/tuna

# OMAP4460 selects the SGX540_120 graphics blobs in vendor/ti.
TARGET_BOARD_OMAP_CPU := 4460

$(call inherit-product, hardware/ti/omap4/omap4.mk)

# The shipping level selects the VINTF framework compatibility matrix.
$(call inherit-product, $(SRC_TARGET_DIR)/product/product_launched_with_k.mk)

# The 3.4 dm-verity target takes exactly ten table arguments, and apexd adds
# optional arguments to the verity table of every APEX it mounts from /data.
# Uncompressed APEXes stay on /system, where apexd mounts them without one.
# product_config.mk applies the override after every product makefile, so it
# outranks the value that base_system.mk inherits from updatable_apex.mk.
OVERRIDE_PRODUCT_COMPRESSED_APEX := false

DEVICE_PACKAGE_OVERLAYS += $(DEVICE_FOLDER)/overlay

PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xhdpi
PRODUCT_CHARACTERISTICS := nosdcard

# Init and first-stage mount. The first-stage init in the boot ramdisk
# reads fstab.<androidboot.hardware> from the ramdisk root. ueventd parses
# /system/etc/ueventd.rc, which imports /vendor/etc/ueventd.rc; it reads
# /vendor/ueventd.rc only when ro.product.first_api_level is 31 or lower,
# and the system build.prop drops that key.
PRODUCT_COPY_FILES += \
    $(DEVICE_FOLDER)/rootdir/fstab.tuna:$(TARGET_COPY_OUT_RAMDISK)/fstab.tuna \
    $(DEVICE_FOLDER)/rootdir/fstab.tuna:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.tuna \
    $(DEVICE_FOLDER)/rootdir/init.tuna.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.tuna.rc \
    $(DEVICE_FOLDER)/rootdir/init.tuna.usb.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.tuna.usb.rc \
    $(DEVICE_FOLDER)/rootdir/android.hardware.sensors@1.0-service.tuna.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/android.hardware.sensors@1.0-service.tuna.rc \
    $(DEVICE_FOLDER)/rootdir/ueventd.tuna.rc:$(TARGET_COPY_OUT_VENDOR)/etc/ueventd.rc \
    $(DEVICE_FOLDER)/rootdir/tee-fs-setup.sh:$(TARGET_COPY_OUT_VENDOR)/bin/tee-fs-setup.sh

# The formatter that tee-fs-setup.sh runs; a vendor domain cannot execute /system/bin.
PRODUCT_PACKAGES += \
    mke2fs.vendor

# Audio
PRODUCT_PACKAGES += \
    android.hardware.audio@6.0-impl \
    android.hardware.audio.effect@6.0-impl \
    android.hardware.audio.service \
    audio.primary.tuna \
    audio.usb.default \
    audio.r_submix.default

PRODUCT_COPY_FILES += \
    frameworks/av/media/libeffects/data/audio_effects.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_effects.xml \
    $(DEVICE_FOLDER)/audio/policy/audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/a2dp_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/a2dp_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/usb_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/usb_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml

# Bluetooth
PRODUCT_PACKAGES += \
    android.hardware.bluetooth@1.0-impl \
    android.hardware.bluetooth@1.0-service \
    libbt-vendor

PRODUCT_SOONG_NAMESPACES += hardware/broadcom/libbt

# Camera: HAL1 behind the legacy provider; dumpdcc copies the sensor
# calibration from the camera module flash into the DCC directory that
# the OMX camera proxy reads at DCC_Init(). The camera app is Camera2 from
# handheld_product.mk, which camera2.portability.force_api=1 (omap4.mk)
# keeps on the API1 path. ro.camera.legacy_camera2_shim routes Java camera2
# clients of these HAL1 devices through the framework's legacy shim;
# debug.camera.legacy_record_stream=false keeps its recording on the GL
# path, since camera.omap4 implements no YUV data-callback video mode.
PRODUCT_PACKAGES += \
    android.hardware.camera.provider@2.4-impl \
    android.hardware.camera.provider@2.4-service \
    camera.device@1.0-impl \
    camera.omap4 \
    dumpdcc

PRODUCT_PROPERTY_OVERRIDES += \
    camera.disable_zsl_mode=1 \
    ro.camera.legacy_camera2_shim=true \
    debug.camera.legacy_record_stream=false \
    media.stagefright.legacyencoder=true \
    media.stagefright.less-secure=true

# DRM
PRODUCT_PACKAGES += \
    android.hardware.drm@1.0-impl \
    android.hardware.drm@1.0-service

# GNSS: the SiRF blob behind the tuna shim
PRODUCT_PACKAGES += \
    android.hardware.gnss@1.0-impl.legacy \
    android.hardware.gnss@1.0-service.legacy \
    gps.tuna \
    libshim_gps_ssl

PRODUCT_COPY_FILES += \
    $(DEVICE_FOLDER)/gps/gps.conf:$(TARGET_COPY_OUT_VENDOR)/etc/gps.conf

# Graphics: gralloc and hwcomposer are the DDK 1.14 blobs. gralloc loads in
# process through the passthrough allocator and mapper; hwcomposer.omap4
# runs in the composer 2.1 service, which wraps the HWC1 module in
# hwc2on1adapter (Android 11 builds no composer -impl library).
PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator@2.0-impl \
    android.hardware.graphics.composer@2.1-service \
    android.hardware.graphics.mapper@2.0-impl-2.1 \
    android.hardware.memtrack@1.0-impl \
    android.hardware.memtrack@1.0-service

# DDK 1.14's glTexSubImage2D() into an EGLImage texture ignores the gralloc
# stride; hwui fills hardware bitmaps through a CPU mapping instead.
PRODUCT_PROPERTY_OVERRIDES += \
    ro.hwui.hardware_bitmap_cpu_upload=true

# Skia replaces every color clear on the SGX540 with a full-screen draw;
# usedrawinsteadofclear=false issues glClear, which a tile-based GPU can
# fold into the tile load. savebehind=false records fading edges as a plain
# save, so they clip hard instead of copying the partial frame out of the
# render target mid-pass.
PRODUCT_PROPERTY_OVERRIDES += \
    renderthread.skia.usedrawinsteadofclear=false \
    renderthread.skia.savebehind=false

# DDK 1.14 advertises OpenGL ES 2.0 only.
PRODUCT_PROPERTY_OVERRIDES += \
    ro.opengles.version=131072 \
    ro.hardware.egl=POWERVR_SGX540_120 \
    debug.renderengine.backend=gles \
    ro.surface_flinger.running_without_sync_framework=true \
    vendor.hwc2on1.prepare_needs_client_target=true \
    ro.zygote.disable_gl_preload=true \
    ro.bq.gpu_to_cpu_unsupported=1 \
    ro.sf.lcd_density=320 \
    debug.vfr.enable=0 \
    persist.hwc.bltpolicy=0

# Health
PRODUCT_PACKAGES += \
    android.hardware.health@2.1-impl \
    android.hardware.health@2.1-service

# Keymaster 3.0 passthrough. createKeymaster3Device() opens keystore.tuna, a
# keymaster1 module that keeps 2048-bit RSA in the TrustZone SST token and the
# other algorithms in an embedded SoftKeymasterDevice; km_compat wraps it for
# keystore2 at the TEE security level.
PRODUCT_PACKAGES += \
    android.hardware.keymaster@3.0-impl \
    android.hardware.keymaster@3.0-service \
    keystore.tuna

PRODUCT_PACKAGES += \
    android.hardware.gatekeeper@1.0-service.software

# Lights
PRODUCT_PACKAGES += \
    android.hardware.light@2.0-impl \
    android.hardware.light@2.0-service \
    lights.tuna

# Media
PRODUCT_COPY_FILES += \
    $(DEVICE_FOLDER)/media_profiles.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_profiles_V1_0.xml \
    $(DEVICE_FOLDER)/media_codecs.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_audio.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_google_audio.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_telephony.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_google_telephony.xml \
    frameworks/av/media/libstagefright/data/media_codecs_google_video.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_google_video.xml

# 22.2 lists every Codec 2.0 component beside OMX with OMX ranked first; the
# DOMX components stay HIDL IOmx 1.0 under ACodec.
PRODUCT_PROPERTY_OVERRIDES += \
    debug.stagefright.ccodec=4

# On an early-suspend kernel a "mem" write to /sys/power/state returns success at
# once and the kernel suspends later, when its last kernel wakelock drops. The
# suspend HAL counts each write as a good suspend and retries at its base
# interval while a kernel wakelock is held. The kernel grants a "mem" write
# only once early suspend is complete and no other kernel wakelock is held,
# so a retry finds the device idle and 100 ms bounds the awake gap that
# follows a released wakelock.
PRODUCT_VENDOR_PROPERTIES += \
    suspend.base_sleep_time_millis=100

# Power: matrix 5 lists android.hardware.power only as AIDL. The service wraps
# power.omap4 from hardware/ti/omap4 libpower.
PRODUCT_PACKAGES += \
    android.hardware.power-service.tuna \
    power.omap4

# RIL: rild serves radio 1.1 from libril and the legacy wrapper re-registers
# it as radio 1.4 under the same slot name.
PRODUCT_PACKAGES += \
    android.hardware.radio@1.4-service.legacy \
    libsecril-client \
    libsecril-compat \
    libsecril-shim

# Sensors
PRODUCT_PACKAGES += \
    android.hardware.sensors@1.0-impl \
    android.hardware.sensors@1.0-service \
    sensors.tuna

# USB
PRODUCT_PACKAGES += \
    android.hardware.usb@1.3-service.basic

# The 3.0 kernel has no bpf(2). The legacy-kernel bpfloader and netd read
# ro.kernel.ebpf.supported (default true) to skip loading BPF objects and keep
# traffic accounting on xt_qtaguid and xt_quota2.
PRODUCT_PROPERTY_OVERRIDES += \
    ro.kernel.ebpf.supported=false

# Linux 3.4 has no userfaultfd or MREMAP_DONTUNMAP, so ART runs the
# concurrent copying collector. With the default setting the build tags an
# unknown kernel as uffd-capable and dexpreopts the boot image and apps with
# -Xgc:CMC (soong dexpreopt buildUffdGcFlag).
PRODUCT_ENABLE_UFFD_GC := false

# The tuna 3.0 kernel implements memfd_create at syscall 385.
PRODUCT_PROPERTY_OVERRIDES += \
    ro.kernel.memfd_create.supported=true

# adbd takes the blocking FunctionFS transport (daemon/usb_legacy.cpp) with
# read(2)/write(2) on the bulk endpoints; ro.adb.nonblocking_ffs=false selects
# it in usb_init() and sys.usb.ffs.aio_compat=true picks read/write over
# per-call AIO inside it.
PRODUCT_PROPERTY_OVERRIDES += \
    ro.adb.nonblocking_ffs=false \
    sys.usb.ffs.aio_compat=true

# post_process_props.py writes persist.sys.usb.config=none into every
# build.prop that names no value, and init loads product/etc/build.prop
# last, so a debuggable build names adb there to start with USB debugging.
ifneq ($(TARGET_BUILD_VARIANT),user)
PRODUCT_PRODUCT_PROPERTIES += \
    persist.sys.usb.config=adb
endif

# Vibrator: the timed_output vibrator through vibrator.default
PRODUCT_PACKAGES += \
    android.hardware.vibrator@1.0-impl \
    android.hardware.vibrator@1.0-service \
    vibrator.default

# Wifi
PRODUCT_PACKAGES += \
    android.hardware.wifi@1.0-service.legacy-lazy \
    hostapd \
    libwpa_client \
    wificond \
    wpa_supplicant \
    wpa_supplicant.conf

PRODUCT_COPY_FILES += \
    $(DEVICE_FOLDER)/wifi/wpa_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant_overlay.conf \
    $(DEVICE_FOLDER)/wifi/p2p_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/p2p_supplicant_overlay.conf

PRODUCT_PROPERTY_OVERRIDES += \
    wifi.interface=wlan0

# Symlinks
PRODUCT_PACKAGES += \
    tuna_hdcp_keys

# Filesystem tools
PRODUCT_PACKAGES += \
    e2fsck \
    fsck.f2fs \
    make_f2fs

# Key maps
PRODUCT_COPY_FILES += \
    $(DEVICE_FOLDER)/keymap/tuna-gpio-keypad.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/tuna-gpio-keypad.kl \
    $(DEVICE_FOLDER)/keymap/tuna-gpio-keypad.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/tuna-gpio-keypad.kcm \
    $(DEVICE_FOLDER)/keymap/sec_jack.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/sec_jack.kl \
    $(DEVICE_FOLDER)/keymap/sec_jack.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/sec_jack.kcm \
    $(DEVICE_FOLDER)/keymap/sii9234_rcp.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/sii9234_rcp.kl \
    $(DEVICE_FOLDER)/keymap/sii9234_rcp.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/sii9234_rcp.kcm \
    $(DEVICE_FOLDER)/touchscreen/Melfas_MMSxxx_Touchscreen.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/Melfas_MMSxxx_Touchscreen.idc

# Hardware features. The Go profile supplies handheld_core_hardware.xml.
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml \
    frameworks/native/data/etc/android.hardware.camera.flash-autofocus.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.flash-autofocus.xml \
    frameworks/native/data/etc/android.hardware.camera.front.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.front.xml \
    frameworks/native/data/etc/android.hardware.location.gps.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.location.gps.xml \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml \
    frameworks/native/data/etc/android.hardware.wifi.direct.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.direct.xml \
    frameworks/native/data/etc/android.hardware.sensor.accelerometer.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.accelerometer.xml \
    frameworks/native/data/etc/android.hardware.sensor.barometer.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.barometer.xml \
    frameworks/native/data/etc/android.hardware.sensor.compass.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.compass.xml \
    frameworks/native/data/etc/android.hardware.sensor.gyroscope.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.gyroscope.xml \
    frameworks/native/data/etc/android.hardware.sensor.light.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.light.xml \
    frameworks/native/data/etc/android.hardware.sensor.proximity.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.proximity.xml \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.jazzhand.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.jazzhand.xml \
    frameworks/native/data/etc/android.hardware.usb.accessory.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.accessory.xml \
    frameworks/native/data/etc/android.hardware.usb.host.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.host.xml \
    frameworks/native/data/etc/android.software.sip.voip.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.sip.voip.xml

# Low RAM. ro.config.low_ram (from the Go profile) moves only system_server's
# own windows to software rendering (ThreadedRenderer.initForSystemProcess());
# SystemUI and apps keep the GPU. One dex2oat thread, for app and boot image
# compiles alike, bounds the compiler's peak arena on the dual A9. With the
# in-kernel lowmemorykiller nothing reads per-app memcg soft limits, and the
# 3.0 memcg charges every app's group from lowmem, so apps share the root
# group (libprocessgroup/processgroup.cpp:103-105 defaults it to low_ram).
# madvise-random turns off readahead on dex, oat and art mappings, as
# go_defaults_512.prop does.
PRODUCT_PROPERTY_OVERRIDES += \
    dalvik.vm.dex2oat-threads=1 \
    dalvik.vm.image-dex2oat-threads=1 \
    dalvik.vm.madvise-random=true \
    pm.dexopt.shared=quicken \
    ro.config.per_app_memcg=false \
    ro.config.small_battery=true

# Apps without a profile preopt at verify. SystemUI and the launcher, which
# vendor/lineage/config/common.mk and common_mobile.mk list as speed apps,
# compile with the speed filter (build/soong/dexpreopt/dexpreopt.go).
PRODUCT_DEX_PREOPT_DEFAULT_COMPILER_FILTER := verify

$(call inherit-product, frameworks/native/build/phone-xhdpi-1024-dalvik-heap.mk)

$(call inherit-product, hardware/broadcom/wlan/bcmdhd/firmware/bcm4330/device-bcm.mk)

$(call inherit-product, vendor/samsung/tuna/tuna-vendor.mk)
