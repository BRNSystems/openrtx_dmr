##
## OpenRTX - Modular Open Source Radio Firmware
##
project('OpenRTX', ['c', 'cpp'],
  version : '0.4.5',
  default_options : ['warning_level=3', 'b_staticpic=false'])

##
## Optional defines, common to all souces (e.g. to enable debugging)
##

openrtx_def = {}

##
## UI font configuration, only one uncommented at a time
##

openrtx_def += {'FONT_UBUNTU_REGULAR': ''}
# openrtx_def += {'FONT_FREE_SANS': ''}

##
## Firmware configuration parameters
##

#openrtx_def += {}


##
## ----------------- Platform-independent source files -------------------------
##

##
## OpenRTX core sources
##

# The place of the bit fields of settings_t, for core/settings_table.c
settings_bits_h = custom_target('settings_bits_h',
                                input   : 'openrtx/include/core/settings.h',
                                output  : 'settings_bits.h',
                                command : [find_program('scripts/settings_bits.py'),
                                           '@INPUT@', '@OUTPUT@'])
# The help of the settings, packed: 21 KB of flash instead of 53
settings_help_packed_h = custom_target('settings_help_packed_h',
                                       input        : 'openrtx/src/core/settings_help.c',
                                       output       : 'settings_help_packed.h',
                                       depend_files : ['scripts/settings_doc.py',
                                                       'openrtx/include/core/settings_table.h',
                                                       'openrtx/include/core/ook_presets.h',
                                                       'openrtx/include/core/pocsag_rx.h'],
                                       command      : [find_program('scripts/help_pack.py'),
                                                       '@OUTPUT@'])
settings_gen_dep = declare_dependency(sources : [settings_bits_h,
                                                 settings_help_packed_h])

openrtx_src = ['openrtx/src/core/state.c',
               'openrtx/src/core/settings_default.c',
               'openrtx/src/core/threads.c',
               'openrtx/src/core/battery.c',
               'openrtx/src/core/trace.c',
               'openrtx/src/core/graphics.c',
               'openrtx/src/core/theme.c',
               'openrtx/src/core/input.c',
               'openrtx/src/core/utils.c',
               'openrtx/src/core/text_wrap.c',
               'openrtx/src/core/queue.c',
               'openrtx/src/core/chan.c',
               'openrtx/src/core/gps.c',
               'openrtx/src/core/gps_grid.c',
               'openrtx/src/core/aprs_stations.c',
               'openrtx/src/core/sonde_rx.c',
               'openrtx/src/core/ook_rx.c',
               'openrtx/src/core/position.c',
               'openrtx/src/core/aprs_digi.c',
               'openrtx/src/core/aprs_auto.c',
               'openrtx/src/core/aprs_away.c',
               'openrtx/src/core/aprs_beacon.c',
               'openrtx/src/core/msg_delivery.c',
               'openrtx/src/core/dsp.cpp',
               'openrtx/src/core/cps.c',
               'openrtx/src/core/crc.c',
               'openrtx/src/core/dcs.c',
               'openrtx/src/core/tone_search.c',
               'openrtx/src/core/tx_timer.c',
               'openrtx/src/core/roger_beep.c',
               'openrtx/src/core/SelcallDecoder.cpp',
               'openrtx/src/core/DtmfDecoder.cpp',
               'openrtx/src/core/code_squelch.c',
               'openrtx/src/protocols/data/MskDemodulator.cpp',
               'openrtx/src/protocols/data/MskFrameSync.cpp',
               'openrtx/src/protocols/data/MskIdDecoder.cpp',
               'openrtx/src/protocols/data/MskModulator.cpp',
               'openrtx/src/core/mdc_tx.cpp',
               'openrtx/src/core/dtmf_keys.c',
               'openrtx/src/protocols/data/mdc1200.c',
               'openrtx/src/protocols/data/fleetsync.c',
               'openrtx/src/core/fm_rxid.cpp',
               'openrtx/src/core/fm_rx_filter.c',
               'openrtx/src/core/rx_filter.cpp',
               'openrtx/src/core/RxFilter.cpp',
               'openrtx/src/core/ToneFinder.cpp',
               'openrtx/src/core/selcall.c',
               'openrtx/src/core/rssi.c',
               'openrtx/src/core/scope.c',
               'openrtx/src/core/foxhunt.c',
               'openrtx/src/core/fs_path.c',
               'openrtx/src/core/scan.c',
               'openrtx/src/core/dmr_roam.c',
               'openrtx/src/core/voice_level.c',
               'openrtx/src/core/scan_skip.c',
               'openrtx/src/core/dualwatch.c',
               'openrtx/src/core/mesh.c',
               'openrtx/src/core/data_heard.c',
               'openrtx/src/core/base64.c',
               'openrtx/src/core/inet.c',
               'openrtx/src/core/ip_packet.c',
               'openrtx/src/core/game_random.c',
               'openrtx/src/core/game_session.c',
               'openrtx/src/core/game_link.c',
               'openrtx/src/protocols/data/dmr_udp.c',
               'openrtx/src/protocols/data/net_pack.c',
               'openrtx/src/core/pack.c',
               'openrtx/src/core/bandplan.c',
               'openrtx/src/core/converter.c',
               'openrtx/src/core/datetime.c',
               'openrtx/src/core/openrtx.c',
               'openrtx/src/core/audio_codec.c',
               'openrtx/src/core/codec2_state.c',
               'openrtx/src/core/standby.c',
               'openrtx/src/core/rx_watch.c',
               'openrtx/src/core/rx_all.c',
               'openrtx/src/core/codec_pipe.c',
               'openrtx/src/core/audio_stream.c',
               'openrtx/src/core/audio_path.cpp',
               'openrtx/src/core/SymbolStream.cpp',
               'openrtx/src/core/data_conversion.c',
               'openrtx/src/core/tx_power.c',
               'openrtx/src/core/memory_profiling.cpp',
               'openrtx/src/core/voicePrompts.c',
               'openrtx/src/core/voice_data.c',
               'openrtx/src/core/voicePromptUtils.c',
               'openrtx/src/core/voicePromptData.S',
               'openrtx/src/core/nvmem_access.c',
               'openrtx/src/protocols/data/ook.c',
               'openrtx/src/protocols/data/ook_rx.c',
               'openrtx/src/protocols/data/OokReader.cpp',
               'openrtx/src/protocols/data/ook_rx/ook_bits.c',
               'openrtx/src/protocols/data/ook_rx/ook_remote.c',
               'openrtx/src/protocols/data/ook_rx/ook_intertechno.c',
               'openrtx/src/protocols/data/ook_rx/ook_manchester.c',
               'openrtx/src/protocols/data/ook_rx/ook_keeloq.c',
               'openrtx/src/protocols/data/ook_rx/ook_nexus.c',
               'openrtx/src/protocols/data/ook_rx/ook_lacrosse.c',
               'openrtx/src/protocols/data/ook_rx/ook_oregon.c',
               'openrtx/src/protocols/data/ook_rx/ook_wh2.c',
               'openrtx/src/protocols/data/ook_rx/ook_sl109.c',
               'openrtx/src/protocols/data/ook_rx/ook_acurite.c',
               'openrtx/src/protocols/data/ook_rx/ook_f007th.c',
               'openrtx/src/protocols/data/ax25.c',
               'openrtx/src/protocols/data/ax25_modulator.c',
               'openrtx/src/protocols/data/ax25_demodulator.c',
               'openrtx/src/protocols/data/fx25.c',
               'openrtx/src/protocols/data/il2p.c',
               'openrtx/src/protocols/data/rs41.c',
               'openrtx/src/protocols/data/same.c',
               'openrtx/src/protocols/data/SameDecoder.cpp',
               'openrtx/src/protocols/data/ToneSlicer.cpp',
               'openrtx/src/protocols/data/dsc.c',
               'openrtx/src/protocols/data/DscDecoder.cpp',
               'openrtx/src/protocols/data/BiphaseReceiver.cpp',
               'openrtx/src/protocols/data/beacon406.c',
               'openrtx/src/protocols/data/Beacon406Receiver.cpp',
               'openrtx/src/protocols/data/dfm.c',
               'openrtx/src/protocols/data/DfmReceiver.cpp',
               'openrtx/src/protocols/data/bch31.c',
               'openrtx/src/protocols/data/flex.c',
               'openrtx/src/protocols/data/FlexReceiver.cpp',
               'openrtx/src/protocols/data/Rs41Demodulator.cpp',
               'openrtx/src/protocols/data/Il2pReceiver.cpp',
               'openrtx/src/core/reed_solomon.c',
               'openrtx/src/protocols/data/aprs.c',
               'openrtx/src/protocols/data/cw.c',
               'openrtx/src/protocols/data/hell.c',
               'openrtx/src/protocols/data/dtmf.c',
               'openrtx/src/protocols/data/sstv.c',
               'openrtx/src/protocols/SSTV/Modes.cpp',
               'openrtx/src/protocols/SSTV/Discriminator.cpp',
               'openrtx/src/protocols/SSTV/Decoder.cpp',
               'openrtx/src/protocols/data/sms_history.c',
               'openrtx/src/protocols/data/pocsag.c',
               'openrtx/src/protocols/data/pocsag_modulator.c',
               'openrtx/src/protocols/data/rtty.c',
               'openrtx/src/protocols/data/rtty_sms.c',
               'openrtx/src/rtx/rtx.cpp',
               'openrtx/src/rtx/OpMode_FM.cpp',
               'openrtx/src/rtx/OpMode_APRS.cpp',
               'openrtx/src/rtx/beacon_channel.cpp',
               'openrtx/src/rtx/radio_use.cpp',
               'openrtx/src/rtx/all_modes.cpp',
               'openrtx/src/rtx/OpMode_Detect.cpp',
               'openrtx/src/rtx/OpMode_Sonde.cpp',
               'openrtx/src/rtx/OpMode_CW.cpp',
               'openrtx/src/rtx/OpMode_SSTV.cpp',
               'openrtx/src/rtx/sstv_rx.c',
               'openrtx/src/rtx/OpMode_M17.cpp',
               'openrtx/src/rtx/OpMode_OOK.cpp',
               'openrtx/src/rtx/OpMode_POCSAG.cpp',
               'openrtx/src/rtx/OpMode_RTTY.cpp',
               'openrtx/src/rtx/OpMode_Scope.cpp',
               'openrtx/src/protocols/M17/Golay.cpp',
               'openrtx/src/protocols/M17/MetaText.cpp',
               'openrtx/src/protocols/M17/Callsign.cpp',
               'openrtx/src/core/m17_address.cpp',
               'openrtx/src/protocols/M17/Modulator.cpp',
               'openrtx/src/protocols/M17/Demodulator.cpp',
               'openrtx/src/protocols/M17/FrameEncoder.cpp',
               'openrtx/src/protocols/M17/Packet.cpp',
               'openrtx/src/protocols/M17/FastFormat.cpp',
               'openrtx/src/protocols/M17/FastCodec.cpp',
               'openrtx/src/protocols/M17/PacketArq.cpp',
               'openrtx/src/protocols/M17/Bundle.cpp',
               'openrtx/src/protocols/M17/SpeedControl.cpp',
               'openrtx/src/protocols/M17/FastShaper.cpp',
               'openrtx/src/protocols/M17/SmsPacket.cpp',
               'openrtx/src/protocols/M17/Bert.cpp',
               'openrtx/src/protocols/M17/FrameBits.cpp',
               'openrtx/src/protocols/M17/FrameDecoder.cpp',
               'openrtx/src/protocols/M17/LinkSetupFrame.cpp',
               'openrtx/src/protocols/YSF/Coding.cpp',
               'openrtx/src/protocols/YSF/Fich.cpp',
               'openrtx/src/protocols/YSF/FrameEncoder.cpp',
               'openrtx/src/protocols/YSF/FrameDecoder.cpp',
               'openrtx/src/protocols/YSF/Modulator.cpp',
               'openrtx/src/protocols/YSF/Demodulator.cpp',
               'openrtx/src/core/BasebandIn.cpp',
               'openrtx/src/core/BasebandOut.cpp',
               'openrtx/src/protocols/NXDN/Coding.cpp',
               'openrtx/src/protocols/NXDN/Demodulator.cpp',
               'openrtx/src/protocols/NXDN/FrameDecoder.cpp',
               'openrtx/src/protocols/NXDN/FrameEncoder.cpp',
               'openrtx/src/protocols/NXDN/Shaper.cpp',
               'openrtx/src/protocols/ModeDetector.cpp',
               'openrtx/src/protocols/P25/CallDecoder.cpp',
               'openrtx/src/protocols/P25/Demodulator.cpp',
               'openrtx/src/protocols/P25/Nid.cpp',
               'openrtx/src/protocols/DSTAR/Coding.cpp',
               'openrtx/src/protocols/DSTAR/Demodulator.cpp',
               'openrtx/src/protocols/DSTAR/FrameEncoder.cpp',
               'openrtx/src/protocols/DSTAR/Header.cpp',
               'openrtx/src/protocols/DSTAR/PositionReader.cpp',
               'openrtx/src/protocols/DSTAR/Shaper.cpp',
               'openrtx/src/protocols/DSTAR/SlowDataDecoder.cpp']

openrtx_inc = ['openrtx/include', 'platform']

##
## OpenRTX UI sources
##

ui_src_default = ['openrtx/src/ui/default/ui.c',
                  'openrtx/src/ui/default/ui_main.c',
                  'openrtx/src/ui/default/ui_home.c',
                  'openrtx/src/ui/default/ui_menu.c',
                  'openrtx/src/ui/default/ui_scope.c',
                  'openrtx/src/ui/default/ui_foxhunt.c',
                  'openrtx/src/ui/default/ui_lastheard.c',
                  'openrtx/src/ui/default/ui_waypoints.c',
                  'openrtx/src/ui/default/ui_repeaters.c',
                  'openrtx/src/ui/default/ui_trip.c',
                  'openrtx/src/ui/default/ui_aprs.c',
                  'openrtx/src/ui/default/ui_aprs_beacon.c',
                  'openrtx/src/ui/default/ui_dmr_extras.c',
                  'openrtx/src/ui/default/ui_selcall.c',
                  'openrtx/src/ui/default/ui_security.c',
                  'openrtx/src/ui/default/ui_standby.c',
                  'openrtx/src/ui/default/ui_m17extras.c',
                  'openrtx/src/ui/default/ui_cpsedit.c',
                  'openrtx/src/ui/default/ui_files.c',
                  'openrtx/src/ui/default/ui_xfer.c',
                  'openrtx/src/ui/default/ui_editor.c',
                  'openrtx/src/ui/default/ui_imageview.c',
                  'openrtx/src/ui/default/ui_tools.c',
                  'openrtx/src/ui/default/ui_diag.c',
                  'openrtx/src/ui/default/ui_nettools.c',
                  'openrtx/src/ui/default/ui_netclient.c',
                  'openrtx/src/ui/default/ui_browser.c',
                  'openrtx/src/ui/default/ui_terminal.c',
                  'openrtx/src/ui/default/ui_field.c',
                  'openrtx/src/ui/default/ui_satellites.c',
                  'openrtx/src/ui/default/ui_radar.c',
                  'openrtx/src/ui/default/ui_map.c',
                  'openrtx/src/ui/default/ui_place.c',
                  'openrtx/src/ui/default/ui_spectrum.c',
                  'openrtx/src/ui/default/ui_qr.c',
                  'openrtx/src/ui/default/ui_battery.c',
                  'openrtx/src/ui/default/ui_sky.c',
                  'openrtx/src/ui/default/ui_fixed.c',
                  'openrtx/src/ui/default/ui_converter.c',
                  'openrtx/src/ui/default/ui_missed.c',
                  'openrtx/src/ui/default/ui_overreport.c',
                  'openrtx/src/ui/default/ui_profile.c',
                  'openrtx/src/ui/default/ui_shortcut.c',
                  'openrtx/src/ui/default/ui_zoneplace.c',
                  'openrtx/src/ui/default/ui_relay.c',
                  'openrtx/src/ui/default/ui_lone.c',
                  'openrtx/src/ui/default/ui_morse.c',
                  'openrtx/src/ui/default/ui_totp.c',
                  'openrtx/src/ui/default/ui_pace.c',
                  'openrtx/src/ui/default/ui_schedule.c',
                  'openrtx/src/ui/default/ui_rollcall.c',
                  'openrtx/src/ui/default/ui_scripts.c',
                  'openrtx/src/ui/default/ui_dmr_call.c',
                  'openrtx/src/ui/default/ui_channel_dir.c',
                  'openrtx/src/ui/default/ui_channel_digits.c',
                  'openrtx/src/ui/default/ui_find.c',
                  'openrtx/src/ui/default/ui_games.c',
                  'openrtx/src/ui/default/ui_games_draw.c',
                  'openrtx/src/ui/default/ui_scope_settings.c',
                  'openrtx/src/ui/default/ui_recorder.c',
                  'openrtx/src/ui/default/ui_messenger.c',
                  'openrtx/src/ui/default/ui_msg_delivery.c',
                  'openrtx/src/ui/default/ui_msg_notice.c',
                  'openrtx/src/ui/default/ui_settings_list.c',
                  'openrtx/src/ui/default/ui_help.c',
                  'openrtx/src/ui/default/ui_menu_help.c',
                  'openrtx/src/ui/default/ui_scan.c',
                  'openrtx/src/ui/default/ui_dual.c',
                  'openrtx/src/ui/default/ui_roam.c',
                  'openrtx/src/ui/default/ui_nxdn.c',
                  'openrtx/src/ui/default/ui_dstar.c',
                  'openrtx/src/ui/default/ui_p25.c',
                  'openrtx/src/ui/default/ui_rx_all.c',
                  'openrtx/src/ui/default/ui_ysf.c',
                  'openrtx/src/ui/default/ui_strings.c']

ui_src_module17 = ['openrtx/src/ui/module17/ui.c',
                   'openrtx/src/ui/module17/ui_main.c',
                   'openrtx/src/ui/module17/ui_menu.c']

##
## Selection of main entrypoint
##
if get_option('test') != ''
  main_src     = 'tests/platform/'+get_option('test')+'.c'
  openrtx_def += {'RUNNING_TESTSUITE' : ''}
else
  main_src     = 'openrtx/src/main.c'
endif

##
## External libraries
##

# minmea, a lightweight GPS NMEA 0183 parser library
openrtx_src += ['lib/minmea/minmea.c']
openrtx_inc += ['lib/minmea/include']

# QRCode, QR Code generation library
openrtx_src += ['lib/QRCode/qrcode.c']
openrtx_inc += ['lib/QRCode/include']

# QDEC, a very simple, header only, quadrature decoding library
openrtx_inc += ['lib/qdec/include']

# CODEC2, open source speech codec, compile from source on embedded
# Always download the subproject — the Zephyr/CMake build needs the source
# files at subprojects/codec2/src/*.c regardless of which library is used
# for linking. For native builds, prefer system libraries (pkg-config or
# find_library) so homebrew, Nix, and distro packages work. For cross
# builds (embedded), use the subproject build.
codec2_proj = subproject('codec2')
if not meson.is_cross_build()
  # Try pkg-config first (homebrew, Nix, and other pkg-config-based installs)
  codec2_dep = dependency('codec2', method: 'pkg-config', required: false)
  if not codec2_dep.found()
    # Fall back to compiler's built-in library search (libcodec2-dev on Debian/Ubuntu)
    cpp        = meson.get_compiler('cpp')
    codec2_dep = cpp.find_library('codec2', required: false)
  endif
  if not codec2_dep.found()
    codec2_dep = codec2_proj.get_variable('codec2_dep')
  endif
else
  codec2_dep = codec2_proj.get_variable('codec2_dep')
endif

# Catch2, C++ testing framework (only for native/linux builds)
if not meson.is_cross_build()
  catch2_dep = dependency('catch2-with-main', fallback: ['catch2', 'catch2_with_main_dep'])
else
  catch2_dep = disabler()
endif

# littlefs, flash file system of core/fs.c (BSD-3-Clause), linked by the
# targets that define CONFIG_FLASH_FS
littlefs_dep = subproject('littlefs').get_variable('littlefs_dep')

# XPowersLib, library for x-powers power management series
xpowerslib_proj = subproject('XPowersLib')

##
## RTOS
##
subdir('lib/miosix-kernel')

##
## Current git commit or tag
##
r = run_command('git', 'describe', '--tags', '--dirty', '--always')
if r.returncode() != 0
  # it failed
endif
git_version  = '"'+r.stdout().strip()+'"'
openrtx_def += {'GIT_VERSION': git_version}

##
## --------------------- Family-dependent source files -------------------------
##

##
## TYT MDx family
##

mdx_src = ['platform/drivers/NVM/W25Qx.c',
           'platform/drivers/NVM/nvmem_settings_MDx.c',
           'platform/drivers/NVM/nvmem_MDx.c',
           'platform/drivers/audio/audio_MDx.cpp',
           'platform/drivers/baseband/HR_Cx000.cpp',
           'platform/drivers/baseband/HR_C6000.cpp',
           'platform/drivers/tones/toneGenerator_MDx.cpp',
           'platform/drivers/SPI/spi_custom.c',
           'platform/drivers/SPI/spi_bitbang.c']

##
## GDx family: Radioddity GD-77 and Baofeng DM-1801
##

gdx_src = ['platform/targets/GDx/platform.c',
           'platform/targets/GDx/hwconfig.c',
           'platform/drivers/NVM/W25Qx.c',
           'platform/drivers/NVM/AT24Cx_GDx.c',
           'platform/drivers/NVM/nvmem_GDx.c',
           'platform/drivers/CPS/cps_io_native_GDx.c',
           'platform/drivers/ADC/ADC0_GDx.c',
           'platform/drivers/backlight/backlight_GDx.c',
           'platform/drivers/baseband/radio_GDx.cpp',
           'platform/drivers/baseband/HR_Cx000.cpp',
           'platform/drivers/baseband/HR_C6000.cpp',
           'platform/drivers/baseband/AT1846S_GDx.cpp',
           'platform/drivers/baseband/HR_C6000_GDx.cpp',
           'platform/drivers/display/UC1701_GDx.c',
           'platform/drivers/keyboard/keyboard_GDx.c',
           'platform/drivers/audio/audio_GDx.c',
           'platform/drivers/SPI/spi_custom.c',
           'platform/drivers/SPI/spi_bitbang.c',
           'platform/drivers/SPI/spi_mk22.c']

gdx_inc = ['platform/targets/GDx']

##
## --------------------- MCU-dependent source files ----------------------------
##

##
## STM32F405
##

stm32f405_src = ['platform/mcu/STM32F4xx/boot/startup.cpp',
                 'platform/mcu/STM32F4xx/boot/bsp.cpp',
                 'platform/mcu/STM32F4xx/boot/libc_integration.cpp',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_bsp.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_core.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_dcd.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usb_dcd_int.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_desc.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_core.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_ioreq.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_req.c',
                 'platform/mcu/STM32F4xx/drivers/usb/usbd_usr.c',
                 'platform/mcu/STM32F4xx/drivers/usb_vcom.c',
                 'platform/mcu/STM32F4xx/drivers/delays.cpp',
                 'platform/mcu/STM32F4xx/drivers/rtc.c',
                 'platform/mcu/STM32F4xx/drivers/USART3.cpp',
                 'platform/mcu/STM32F4xx/drivers/flash.c',
                 'platform/mcu/STM32F4xx/drivers/rng.c',
                 'platform/mcu/STM32F4xx/drivers/uid.c',
                 'platform/mcu/STM32F4xx/drivers/rcc.c',
                 'platform/mcu/STM32F4xx/drivers/i2c_stm32.c',
                 'platform/drivers/ADC/adc_stm32f4.c',
                 'platform/drivers/SPI/spi_stm32f4.c',
                 'platform/drivers/GPIO/gpio_stm32.c',
                 'platform/drivers/NVM/flash_stm32f4.c',
                 'platform/drivers/audio/stm32_dac.cpp',
                 'platform/drivers/audio/stm32_adc.cpp',
                 'platform/drivers/audio/stm32_pwm.cpp',
                 'platform/drivers/keyboard/cap1206.c',
                 'platform/mcu/CMSIS/Device/ST/STM32F4xx/Source/system_stm32f4xx.c']

stm32f405_inc = ['platform/mcu/CMSIS/Include',
                 'platform/mcu/CMSIS/Device/ST/STM32F4xx/Include',
                 'platform/mcu/STM32F4xx',
                 'platform/mcu/STM32F4xx/drivers',
                 'platform/mcu/STM32F4xx/drivers/usb']

stm32f405_def = {'STM32F405xx': '', 'HSE_VALUE':'8000000'}

stm32f405_src += miosix_cm4f_src
stm32f405_inc += miosix_cm4f_inc
stm32f405_def += miosix_cm4f_def

##
## MK22FN512
##

mk22fn512_src = ['platform/mcu/MK22FN512xxx12/boot/startup.cpp',
                 'platform/mcu/MK22FN512xxx12/boot/bsp.cpp',
                 'platform/mcu/MK22FN512xxx12/boot/libc_integration.cpp',
                 'platform/mcu/MK22FN512xxx12/drivers/delays.cpp',
                 'platform/mcu/MK22FN512xxx12/drivers/I2C0.c',
                 'platform/mcu/MK22FN512xxx12/drivers/rng.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_cdc_acm.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_ch9.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_dci.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_descriptor.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_device_khci.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb/usb_osa_bm.c',
                 'platform/mcu/MK22FN512xxx12/drivers/usb_vcom.c',
                 'platform/drivers/SPI/spi_mk22.c',
                 'platform/drivers/GPIO/gpio_mk22.c',
                 'platform/mcu/CMSIS/Device/NXP/MK22FN512xxx12/Source/system_MK22F51212.c']

mk22fn512_inc = ['platform/mcu/CMSIS/Include',
                 'platform/mcu/CMSIS/Device/NXP/MK22FN512xxx12/Include',
                 'platform/mcu/MK22FN512xxx12',
                 'platform/mcu/MK22FN512xxx12/drivers']

mk22fn512_def = {'MK22FN512xx': ''}

mk22fn512_src += miosix_cm4f_src
mk22fn512_inc += miosix_cm4f_inc
mk22fn512_def += miosix_cm4f_def

##
## STM32H743
##

stm32h743_src = ['platform/mcu/STM32H7xx/boot/startup.cpp',
                 'platform/mcu/STM32H7xx/boot/bsp.cpp',
                 'platform/mcu/STM32H7xx/boot/libc_integration.cpp',
                 'platform/mcu/STM32H7xx/drivers/rcc.cpp',
                 'platform/mcu/STM32H7xx/drivers/delays.cpp',
                 'platform/drivers/GPIO/gpio_stm32.c',
                 'platform/drivers/ADC/adc_stm32h7.c',
                 'platform/drivers/SPI/spi_stm32h7.c',
                 'platform/drivers/GPS/gps_stm32.cpp',
                 'platform/drivers/GPS/nmea_rbuf.c',
                 'platform/drivers/NVM/flash_stm32h7.c',
                 'platform/drivers/audio/stm32_dac.cpp',
                 'platform/drivers/audio/stm32_adc.cpp',
                 'platform/mcu/CMSIS/Device/ST/STM32H7xx/Source/system_stm32h7xx.c']

stm32h743_inc = ['platform/mcu/CMSIS/Include',
                 'platform/mcu/CMSIS/Device/ST/STM32H7xx/Include',
                 'platform/mcu/STM32H7xx',
                 'platform/mcu/STM32H7xx/drivers']

stm32h743_def = {'STM32H743xx': '', 'HSE_VALUE':'25000000'}

stm32h743_src += miosix_cm7_src
stm32h743_inc += miosix_cm7_inc
stm32h743_def += miosix_cm7_def

##
## AT32F423
##

at32f423_src = ['platform/mcu/AT32F423/boot/startup.cpp',
                'platform/mcu/AT32F423/boot/bsp.cpp',
                'platform/mcu/AT32F423/boot/libc_integration.cpp',
                'platform/mcu/AT32F423/drivers/delays.cpp',
                'platform/mcu/AT32F423/drivers/USART6.cpp',
                'platform/drivers/ADC/adc_at32.c',
                'platform/drivers/GPIO/gpio_at32f423.c',
                'platform/mcu/CMSIS/Device/Artery/AT32F423/Source/system_at32f423.c']

at32f423_inc = ['platform/mcu/AT32F423',
                'platform/mcu/AT32F423/drivers',
                'platform/mcu/CMSIS/Include',
                'platform/mcu/CMSIS/Device/Artery/AT32F423/Include']

at32f423_def = {'AT32F423CCT7':'', 'AT32F423xx':''}

at32f423_src += miosix_cm4f_src
at32f423_inc += miosix_cm4f_inc
at32f423_def += miosix_cm4f_def

##
## ----------------------- Platform specializations ----------------------------
##

##
## Linux
##
linux_src = ['platform/targets/linux/emulator/emulator.c',
             'platform/targets/linux/emulator/sdl_engine.c',
             'platform/drivers/display/display_libSDL.c',
             'platform/drivers/keyboard/keyboard_linux.c',
             'platform/drivers/NVM/nvmem_linux.c',
             'platform/drivers/GPS/gps_linux.c',
             'platform/mcu/x86_64/drivers/delays.c',
             'platform/mcu/x86_64/drivers/rng.cpp',
             'platform/mcu/x86_64/drivers/uid.c',
             'platform/drivers/baseband/radio_linux.cpp',
             'platform/drivers/audio/audio_linux.c',
             'platform/drivers/audio/file_source.c',
             'platform/drivers/audio/file_sink.c',
             'platform/drivers/audio/audio_sdl.cpp',
             'platform/targets/linux/platform.c',
             'platform/drivers/tones/toneGenerator_sdl.cpp',
             'platform/drivers/CPS/cps_io_libc.c',
             'platform/drivers/NVM/posix_file.c',
             'platform/mcu/x86_64/drivers/usb_vcom.c',
             'openrtx/src/core/hostlink.c',
             'openrtx/src/core/hostlink_nvm.c',
             'openrtx/src/core/hostlink_scope.c',
             'openrtx/src/core/hostlink_foxhunt.c',
             'openrtx/src/core/hostlink_scan.c',
             'openrtx/src/core/hostlink_log.c',
             'openrtx/src/core/hostlink_shift.c',
             'openrtx/src/core/hostlink_kiss.c',
             'openrtx/src/core/hostlink_sonde.c',
             'openrtx/src/core/hostlink_ook.c',
             'openrtx/src/core/hostlink_xfer.c',
             'openrtx/src/core/hostlink_script.c',
             'openrtx/src/core/script_compile.c',
             'openrtx/src/core/script_vm.c',
             'openrtx/src/core/script_cmd.c',
             'openrtx/src/core/script_guard.c',
             'openrtx/src/core/script_events.c',
             'openrtx/src/core/script_run.c',
             'openrtx/src/core/hostlink_m17.c',
             'openrtx/src/core/slip.c',
             'openrtx/src/core/fs.c',
             'openrtx/src/core/m17_dest.c',
             'openrtx/src/core/sstv_file.c',
             'openrtx/src/core/sstv_save.c',
             'openrtx/src/core/file_browser.c',
             'openrtx/src/core/xfer.c',
             'openrtx/src/core/netcard.c',
             'openrtx/src/core/net_address.c',
             'openrtx/src/core/script_page.c',
             'openrtx/src/core/net_board.c',
             'openrtx/src/core/net_action.c',
             'openrtx/src/core/http_pages.c',
             'openrtx/src/core/http_script.c',
             'openrtx/src/core/http_edit.c',
             'openrtx/src/core/http_guests.c',
             'openrtx/src/core/http_heard.c',
             'openrtx/src/core/http_signal.c',
             'openrtx/src/core/http_satellites.c',
             'openrtx/src/core/http_about.c',
             'openrtx/src/core/http_server.c',
             'openrtx/src/core/http.c',
             'openrtx/src/core/net_guard.c',
             'openrtx/src/core/net_services.c',
             'openrtx/src/core/net_air.c',
             'openrtx/src/core/net_overview.c',
             'openrtx/src/core/remote_status.c',
             'openrtx/src/core/aes256.c',
             'openrtx/src/core/msg_crypt.c',
             'openrtx/src/core/net_hostlink.c',
             'openrtx/src/core/net_auth.c',
             'openrtx/src/core/tcp.c',
             'openrtx/src/core/dns.c',
             'openrtx/src/core/net_socket.c',
             'openrtx/src/core/url.c',
             'openrtx/src/core/net_console.c',
             'openrtx/src/core/net_shell.c',
             'openrtx/src/core/net_talk.c',
             'openrtx/src/core/net_room.c',
             'openrtx/src/core/net_bucket.c',
             'openrtx/src/core/net_term.c',
             'openrtx/src/core/irc.c',
             'openrtx/src/core/hostlink_net.c',
             'openrtx/src/core/browser.c',
             'openrtx/src/core/bookmarks.c',
             'openrtx/src/core/html_text.c',
             'openrtx/src/core/http_client.c',
             'openrtx/src/core/sha256.c',
             'openrtx/src/core/netbridge.c',
             'openrtx/src/core/dmr_net.c',
             'openrtx/src/core/dmr_call.c',
             'openrtx/src/core/channel_dir.c',
             'openrtx/src/protocols/data/dmr_icmp.c',
             'openrtx/src/core/zone_share.c',
             'openrtx/src/protocols/data/filexfer.c',
             'openrtx/src/core/lzpack.c',
             'openrtx/src/protocols/data/fileshare.c',
             'openrtx/src/core/erasure.c',
             'openrtx/src/core/bmp.c',
             'openrtx/src/core/sstv_image.c',
             'openrtx/src/core/text_edit.c',
             'openrtx/src/core/screenshot.c',
             'openrtx/src/core/calc.c',
             'openrtx/src/core/chess.c',
             'openrtx/src/core/game_four.c',
             'openrtx/src/core/game_player.c',
             'openrtx/src/core/game_breakout.c',
             'openrtx/src/core/game_pong.c',
             'openrtx/src/core/game_blocks.c',
             'openrtx/src/core/game_snake.c',
             'openrtx/src/core/game_duel.c',
             'openrtx/src/core/game_2048.c',
             'openrtx/src/core/game_mines.c',
             'openrtx/src/core/cipher.c',
             'openrtx/src/core/formulas.c',
             'openrtx/src/core/log.c',
             'openrtx/src/core/crash_event.c',
             'openrtx/src/core/eventlog.c',
             'openrtx/src/core/gpx.c',
             'openrtx/src/core/gpx_log.c',
             'openrtx/src/core/gps_trip.c',
             'openrtx/src/core/gps_survey.c',
             'openrtx/src/rtx/overlog.c',
             'openrtx/src/core/hostlink_fs.c',
             'openrtx/src/core/hostlink_cps.c',
             'openrtx/src/core/mtp.c',
             'openrtx/src/core/settings_file.c',
             'openrtx/src/protocols/data/sms_history_file.c',
             'openrtx/src/core/userdb.c',
             'openrtx/src/core/callsign_id.c',
             'openrtx/src/core/voice_words.c',
             'openrtx/src/core/settings_table.c',
             'openrtx/src/core/config_file.c',
             'openrtx/src/core/text_file.c',
             'openrtx/src/core/config_sync.c',
             'openrtx/src/core/usb_sync.c',
             'openrtx/src/core/file_job.c',
             'openrtx/src/core/csv.c',
             'openrtx/src/core/ook_presets.c',
             'openrtx/src/core/waypoints.c',
             'openrtx/src/core/sgp4.c',
             'openrtx/src/core/sat_pass.c',
             'openrtx/src/core/sat_list.c',
             'openrtx/src/core/sat_track.c',
             'openrtx/src/core/radar.c',
             'openrtx/src/core/map.c',
             'openrtx/src/core/audio_spectrum.c',
             'openrtx/src/core/qr.c',
             'openrtx/src/core/fox_history.c',
             'openrtx/src/core/idle_off.c',
             'openrtx/src/core/safe_start.c',
             'openrtx/src/core/volume.c',
             'openrtx/src/core/theme_auto.c',
             'openrtx/src/core/battery_log.c',
             'openrtx/src/core/csv_log.c',
             'openrtx/src/core/locator.c',
             'openrtx/src/core/sun.c',
             'openrtx/src/core/missed_calls.c',
             'openrtx/src/core/morse_trainer.c',
             'openrtx/src/core/gateway.c',
             'openrtx/src/core/parrot.c',
             'openrtx/src/core/relay_tx.c',
             'openrtx/src/core/hotspot.c',
             'openrtx/src/core/auto_tx.c',
             'openrtx/src/core/sha1.c',
             'openrtx/src/core/totp.c',
             'openrtx/src/core/tune_target.c',
             'openrtx/src/core/pace.c',
             'openrtx/src/core/schedule.c',
             'openrtx/src/core/roll_call.c',
             'openrtx/src/core/over_report.c',
             'openrtx/src/core/profile.c',
             'openrtx/src/core/shortcut.c',
             'openrtx/src/core/zone_place.c',
             'openrtx/src/core/repeaters.c',
             'openrtx/src/core/pocsag_rx.c',
             'openrtx/src/core/msg_contacts.c',
             'openrtx/src/core/codeplug_csv.c',
             'openrtx/src/core/cps_edit.c',
             'openrtx/src/core/channel_save.c',
             'openrtx/src/core/channel_digits.c',
             'openrtx/src/core/scan_list.c',
             'openrtx/src/core/settings_help.c',
             'openrtx/src/core/channel_text.c',
             'openrtx/src/core/hostlink_config.c',
             'openrtx/src/core/rec_file.c',
             'openrtx/src/core/ima_adpcm.c',
             'openrtx/src/core/rec_queue.c',
             'openrtx/src/core/audio_loop.c',
             'openrtx/src/core/mic_vox.c',
             'openrtx/src/core/mic_comp.c',
             'openrtx/src/core/lone_worker.c',
             'openrtx/src/core/audio_rate.cpp',
             'openrtx/src/core/usb_sound.c',
             'openrtx/src/core/usb_sound_play.c',
             'openrtx/src/core/noise_squelch.c',
             'openrtx/src/core/rec_capture.c',
             'openrtx/src/core/recorder.c',
             'openrtx/src/core/hostlink_recorder.c',
             'platform/drivers/CPS/cps_io_fs.c']

linux_inc = ['platform/targets/linux',
             'platform/mcu/x86_64',
             'platform/targets/linux/emulator',
             'platform/drivers/audio',
             'platform/drivers/tones']

linux_def = {'PLATFORM_LINUX': '', 'VP_USE_FILESYSTEM':''}

sdl_dep     = dependency('SDL2',     required: false)
threads_dep = dependency('threads',  required: false)
linux_src  += openrtx_src
linux_inc  += openrtx_inc
linux_def  += openrtx_def
linux_def  += {'sniprintf':'snprintf', 'vsniprintf':'vsnprintf'}

#
# Standard UI
#
linux_default_src = linux_src + ui_src_default
linux_default_def = linux_def + {'CONFIG_SCREEN_WIDTH': '160', 'CONFIG_SCREEN_HEIGHT': '128', 'CONFIG_PIX_FMT_RGB565': '',
                                 'CONFIG_GPS': '', 'CONFIG_RTC': ''}
linux_small_def   = linux_def + {'CONFIG_SCREEN_WIDTH': '128', 'CONFIG_SCREEN_HEIGHT': '64', 'CONFIG_PIX_FMT_BW': '',
                                 'CONFIG_GPS': '', 'CONFIG_RTC': ''}

#
# Module17 UI
#
linux_mod17_src = linux_src + ui_src_module17
linux_mod17_def = linux_def + {'CONFIG_SCREEN_WIDTH': '128', 'CONFIG_SCREEN_HEIGHT': '64', 'CONFIG_PIX_FMT_BW': ''}

linux_c_args   = ['-ffunction-sections', '-fdata-sections', '-std=gnu17']
linux_cpp_args = ['-ffunction-sections', '-fdata-sections', '-std=c++14']
linux_l_args   = ['-lm', '-lreadline']

# MacOS Clang linker uses -deadstrip instead of --gc-sections
if build_machine.system() == 'darwin'
  linux_l_args += '-Wl,-dead_strip'
else
  linux_l_args += '-Wl,--gc-sections'
endif

# Add AddressSanitizer if required
if get_option('asan')
  linux_c_args   += '-fsanitize=address'
  linux_cpp_args += '-fsanitize=address'
  linux_l_args   += '-fsanitize=address'
endif

# Add Undefined Behaviour Sanitizer if required
if get_option('ubsan')
  linux_c_args   += '-fsanitize=undefined'
  linux_cpp_args += '-fsanitize=undefined'
  linux_l_args   += '-fsanitize=undefined'
endif


##
## TYT MD-3x0 family
##
md3x0_src = ['platform/drivers/CPS/cps_io_native_MD3x0.c',
             'platform/drivers/baseband/SKY72310.c',
             'platform/drivers/baseband/radio_MD3x0.cpp',
             'platform/drivers/baseband/HR_C5000_MDx.cpp',
             'platform/drivers/keyboard/keyboard_MD3x.c',
             'platform/drivers/display/HX8353_MD3x.cpp',
             'platform/drivers/backlight/backlight_MDx.c',
             'platform/drivers/GPS/gps_stm32.cpp',
             'platform/drivers/GPS/nmea_rbuf.c',
             'platform/targets/MD-3x0/platform.c',
             'platform/targets/MD-3x0/hwconfig.c']

md3x0_inc = ['platform/targets/MD-3x0']
md3x0_def = {'PLATFORM_MD3x0': '', 'timegm': 'mktime'}

md3x0_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
md3x0_inc += openrtx_inc + stm32f405_inc
md3x0_def += openrtx_def + stm32f405_def

##
## TYT MD-UV380
##
mduv3x0_src = ['platform/drivers/CPS/cps_io_native_MDUV3x0.c',
               'platform/targets/MD-UV3x0/platform.c',
               'platform/targets/MD-UV3x0/hwconfig.c',
               'platform/drivers/GPS/gps_stm32.cpp',
               'platform/drivers/GPS/nmea_rbuf.c',
               'platform/drivers/keyboard/keyboard_MD3x.c',
               'platform/drivers/display/HX8353_MD3x.cpp',
               'platform/drivers/backlight/backlight_MDx.c',
               'platform/drivers/chSelector/chSelector_UV3x0.c',
               'platform/drivers/audio/Cx000_dac.cpp',
               'platform/drivers/audio/C6000_symtx.cpp',
               'platform/drivers/audio/C6000_slots.cpp',
               'platform/drivers/audio/C6000_fmrx.cpp',
               'platform/drivers/audio/C6000_halves.cpp',
               'platform/drivers/baseband/radio_UV3x0.cpp',
               'platform/drivers/baseband/AT1846S_UV3x0.cpp',
               'platform/drivers/baseband/HR_C6000_UV3x0.cpp',
               'platform/drivers/baseband/dmr_UV3x0.cpp',
               'platform/drivers/audio/stm32_i2s.cpp',
               'openrtx/src/core/dmr_codec.c',
               'openrtx/src/core/codec2_dmr.c',
               'openrtx/src/protocols/data/dmr_data.c',
               'openrtx/src/core/ncm.c',
               'openrtx/src/core/netcard.c',
               'openrtx/src/core/net_address.c',
               'openrtx/src/core/script_page.c',
               'openrtx/src/core/net_board.c',
               'openrtx/src/core/net_action.c',
               'openrtx/src/core/http_pages.c',
               'openrtx/src/core/http_script.c',
               'openrtx/src/core/http_edit.c',
               'openrtx/src/core/http_guests.c',
               'openrtx/src/core/http_heard.c',
               'openrtx/src/core/http_signal.c',
               'openrtx/src/core/http_satellites.c',
               'openrtx/src/core/http_about.c',
               'openrtx/src/core/http_server.c',
               'openrtx/src/core/http.c',
               'openrtx/src/core/net_guard.c',
               'openrtx/src/core/net_hostlink.c',
               'openrtx/src/core/net_air.c',
               'openrtx/src/core/net_overview.c',
               'openrtx/src/core/remote_status.c',
               'openrtx/src/core/aes256.c',
               'openrtx/src/core/msg_crypt.c',
               'openrtx/src/core/net_services.c',
               'openrtx/src/core/net_auth.c',
               'openrtx/src/core/tcp.c',
               'openrtx/src/core/dns.c',
               'openrtx/src/core/net_socket.c',
               'openrtx/src/core/url.c',
               'openrtx/src/core/net_console.c',
               'openrtx/src/core/net_shell.c',
               'openrtx/src/core/net_talk.c',
               'openrtx/src/core/net_room.c',
               'openrtx/src/core/net_bucket.c',
               'openrtx/src/core/net_term.c',
               'openrtx/src/core/irc.c',
               'openrtx/src/core/hostlink_net.c',
               'openrtx/src/core/browser.c',
               'openrtx/src/core/bookmarks.c',
               'openrtx/src/core/html_text.c',
               'openrtx/src/core/http_client.c',
               'openrtx/src/core/sha256.c',
               'openrtx/src/core/netbridge.c',
               'openrtx/src/core/dmr_net.c',
               'openrtx/src/core/dmr_call.c',
               'openrtx/src/core/channel_dir.c',
               'openrtx/src/protocols/data/dmr_icmp.c',
               'openrtx/src/protocols/data/dmr_arq.c',
               'openrtx/src/protocols/data/dmr_sms.c',
               'openrtx/src/protocols/data/dmr_lrrp.c',
               'openrtx/src/protocols/data/dmr_alias.c',
               'openrtx/src/protocols/data/dmr_gps_info.c',
               'openrtx/src/protocols/data/dmr_signal.c',
               'openrtx/src/protocols/data/dmr_colorcode.c',
               'openrtx/src/core/hostlink.c',
               'openrtx/src/core/hostlink_nvm.c',
               'openrtx/src/core/hostlink_scope.c',
               'openrtx/src/core/hostlink_foxhunt.c',
               'openrtx/src/core/hostlink_scan.c',
               'openrtx/src/core/hostlink_log.c',
               'openrtx/src/core/hostlink_shift.c',
               'openrtx/src/core/hostlink_kiss.c',
               'openrtx/src/core/hostlink_sonde.c',
               'openrtx/src/core/hostlink_ook.c',
               'openrtx/src/core/hostlink_xfer.c',
               'openrtx/src/core/hostlink_script.c',
               'openrtx/src/core/script_compile.c',
               'openrtx/src/core/script_vm.c',
               'openrtx/src/core/script_cmd.c',
               'openrtx/src/core/script_guard.c',
               'openrtx/src/core/script_events.c',
               'openrtx/src/core/script_run.c',
               'openrtx/src/core/hostlink_m17.c',
               'openrtx/src/core/slip.c',
               'openrtx/src/core/fs.c',
               'openrtx/src/core/m17_dest.c',
               'openrtx/src/core/sstv_file.c',
               'openrtx/src/core/sstv_save.c',
               'openrtx/src/core/file_browser.c',
               'openrtx/src/core/xfer.c',
               'openrtx/src/core/zone_share.c',
               'openrtx/src/protocols/data/filexfer.c',
               'openrtx/src/core/lzpack.c',
               'openrtx/src/protocols/data/fileshare.c',
               'openrtx/src/core/erasure.c',
               'openrtx/src/core/bmp.c',
               'openrtx/src/core/sstv_image.c',
               'openrtx/src/core/text_edit.c',
               'openrtx/src/core/screenshot.c',
               'openrtx/src/core/calc.c',
               'openrtx/src/core/chess.c',
               'openrtx/src/core/game_four.c',
               'openrtx/src/core/game_player.c',
               'openrtx/src/core/game_breakout.c',
               'openrtx/src/core/game_pong.c',
               'openrtx/src/core/game_blocks.c',
               'openrtx/src/core/game_snake.c',
               'openrtx/src/core/game_duel.c',
               'openrtx/src/core/game_2048.c',
               'openrtx/src/core/game_mines.c',
               'openrtx/src/core/cipher.c',
               'openrtx/src/core/formulas.c',
               'openrtx/src/core/log.c',
               'openrtx/src/core/crash_event.c',
               'openrtx/src/core/eventlog.c',
               'openrtx/src/core/gpx.c',
               'openrtx/src/core/gpx_log.c',
               'openrtx/src/core/gps_trip.c',
               'openrtx/src/core/gps_survey.c',
               'openrtx/src/rtx/overlog.c',
               'openrtx/src/core/hostlink_fs.c',
               'openrtx/src/core/hostlink_cps.c',
               'openrtx/src/core/settings_table.c',
               'openrtx/src/core/config_file.c',
               'openrtx/src/core/text_file.c',
               'openrtx/src/core/config_sync.c',
               'openrtx/src/core/usb_sync.c',
               'openrtx/src/core/file_job.c',
               'openrtx/src/core/csv.c',
               'openrtx/src/core/ook_presets.c',
               'openrtx/src/core/waypoints.c',
               'openrtx/src/core/sgp4.c',
               'openrtx/src/core/sat_pass.c',
               'openrtx/src/core/sat_list.c',
               'openrtx/src/core/sat_track.c',
               'openrtx/src/core/radar.c',
               'openrtx/src/core/map.c',
               'openrtx/src/core/audio_spectrum.c',
               'openrtx/src/core/qr.c',
               'openrtx/src/core/fox_history.c',
               'openrtx/src/core/idle_off.c',
               'openrtx/src/core/safe_start.c',
               'openrtx/src/core/volume.c',
               'openrtx/src/core/theme_auto.c',
               'openrtx/src/core/battery_log.c',
               'openrtx/src/core/csv_log.c',
               'openrtx/src/core/locator.c',
               'openrtx/src/core/sun.c',
               'openrtx/src/core/missed_calls.c',
               'openrtx/src/core/morse_trainer.c',
               'openrtx/src/core/gateway.c',
               'openrtx/src/core/parrot.c',
               'openrtx/src/core/relay_tx.c',
               'openrtx/src/core/hotspot.c',
               'openrtx/src/core/auto_tx.c',
               'openrtx/src/core/sha1.c',
               'openrtx/src/core/totp.c',
               'openrtx/src/core/tune_target.c',
               'openrtx/src/core/pace.c',
               'openrtx/src/core/schedule.c',
               'openrtx/src/core/roll_call.c',
               'openrtx/src/core/over_report.c',
               'openrtx/src/core/profile.c',
               'openrtx/src/core/shortcut.c',
               'openrtx/src/core/zone_place.c',
               'openrtx/src/core/repeaters.c',
               'openrtx/src/core/pocsag_rx.c',
               'openrtx/src/core/msg_contacts.c',
               'openrtx/src/core/codeplug_csv.c',
               'openrtx/src/core/cps_edit.c',
               'openrtx/src/core/channel_save.c',
               'openrtx/src/core/channel_digits.c',
               'openrtx/src/core/scan_list.c',
               'openrtx/src/core/settings_help.c',
               'openrtx/src/core/channel_text.c',
               'openrtx/src/core/hostlink_config.c',
               'platform/drivers/CPS/cps_io_fs.c',
               'openrtx/src/core/mtp.c',
               'platform/mcu/STM32F4xx/drivers/usb_mtp.cpp',
               'platform/mcu/STM32F4xx/drivers/usb_net.cpp',
               'openrtx/src/core/settings_file.c',
               'openrtx/src/protocols/data/sms_history_file.c',
               'openrtx/src/core/userdb.c',
               'openrtx/src/core/callsign_id.c',
               'openrtx/src/core/voice_words.c',
               'openrtx/src/core/rec_file.c',
               'openrtx/src/core/ima_adpcm.c',
               'openrtx/src/core/rec_queue.c',
               'openrtx/src/core/audio_loop.c',
               'openrtx/src/core/mic_vox.c',
               'openrtx/src/core/mic_comp.c',
               'openrtx/src/core/lone_worker.c',
               'openrtx/src/core/audio_rate.cpp',
               'openrtx/src/core/usb_sound.c',
               'openrtx/src/core/usb_sound_play.c',
               'openrtx/src/core/noise_squelch.c',
               'openrtx/src/core/rec_capture.c',
               'openrtx/src/core/recorder.c',
               'openrtx/src/core/hostlink_recorder.c',
               'openrtx/src/rtx/OpMode_DMR.cpp',
               'openrtx/src/rtx/OpMode_DMR2.cpp',
               'openrtx/src/rtx/ModemVoice.cpp',
               'openrtx/src/rtx/OpMode_NXDN.cpp',
               'openrtx/src/rtx/OpMode_DSTAR.cpp',
               'openrtx/src/rtx/OpMode_P25.cpp',
               'openrtx/src/rtx/OpMode_YSF.cpp']

##
## DMR vocoder: AMBE+2 from free software, lib/openambe (mbelib-neo decoder,
## OP25 encoder)
##
openambe_inc = include_directories('lib/openambe/decoder',
                                   'lib/openambe/encoder')
openambe_src = ['lib/openambe/decoder/mbelib.c',
                'lib/openambe/decoder/mbe_adaptive.c',
                'lib/openambe/decoder/mbe_unvoiced_fft.c',
                'lib/openambe/decoder/ambe3600x2400.c',
                'lib/openambe/decoder/ambe3600x2450.c',
                'lib/openambe/decoder/ambe_common.c',
                'lib/openambe/decoder/ecc.c',
                'lib/openambe/decoder/ecc_const.c',
                'lib/openambe/decoder/pffft.c',
                'lib/openambe/encoder/aux_sub.cc',
                'lib/openambe/encoder/basicop2.cc',
                'lib/openambe/encoder/cgolay24128.cpp',
                'lib/openambe/encoder/ch_encode.cc',
                'lib/openambe/encoder/dc_rmv.cc',
                'lib/openambe/encoder/dsp_sub.cc',
                'lib/openambe/encoder/encode.cc',
                'lib/openambe/encoder/imbe_vocoder.cc',
                'lib/openambe/encoder/imbe_vocoder_impl.cc',
                'lib/openambe/encoder/math_sub.cc',
                'lib/openambe/encoder/mbeenc.cpp',
                'lib/openambe/encoder/pe_lpf.cc',
                'lib/openambe/encoder/pitch_est.cc',
                'lib/openambe/encoder/pitch_ref.cc',
                'lib/openambe/encoder/qnt_sub.cc',
                'lib/openambe/encoder/rand_gen.cc',
                'lib/openambe/encoder/sa_encode.cc',
                'lib/openambe/encoder/tbls.cc',
                'lib/openambe/encoder/v_uv_det.cc']
# Real time on the MCU: -O2 over the firmware's -Os, single precision
# constants (no soft double math per frame), no TLS, no SIMD, and the
# third-party code built without the project's warning level.
openambe_args = ['-O2', '-fsingle-precision-constant',
                 '-DMBE_THREAD_LOCAL=', '-DPFFFT_SIMD_DISABLE']
openambe_lib = static_library('openambe', openambe_src,
                              include_directories : openambe_inc,
                              c_args              : openambe_args + ['-std=gnu11'],
                              cpp_args            : openambe_args + ['-std=gnu++14'],
                              override_options    : ['warning_level=0'],
                              build_by_default    : false)
openambe_dep = declare_dependency(link_with           : openambe_lib,
                                  include_directories : openambe_inc)
mduv3x0_src += ['platform/drivers/audio/ambe_open.cpp',
                'platform/mcu/STM32F4xx/drivers/crash_log.c',
                'platform/mcu/STM32F4xx/drivers/watchdog_stm32f4.c']

mduv3x0_inc = ['platform/targets/MD-UV3x0']
# The kernel's error text goes to the crash log (crash_log.h)
mduv3x0_def =  {'PLATFORM_MDUV3x0': '', 'timegm': 'mktime',
                'WITH_ERRLOG': '', 'WITH_ERRLOG_HOOK': ''}

mduv3x0_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
mduv3x0_inc += openrtx_inc + stm32f405_inc
mduv3x0_def += openrtx_def + stm32f405_def
# The voice prompts are a file on the radio's volume, 118 KB
if not get_option('voice_prompts_in_flash')
  mduv3x0_def += {'CONFIG_VP_NO_IMAGE': ''}
endif

##
## TYT MD-UV380 Plus 10W, same as MD-UV380 with swapped pins and a 10W PA
##
mduv3x0p_def = mduv3x0_def + {'PLATFORM_MDUV3x0P': ''}

##
## Variants for radios with the M17 hardware mod (MCU mic and RX audio paths)
##
mduv3x0_mod_def  = mduv3x0_def  + {'CONFIG_MCU_AUDIO_MOD': ''}
mduv3x0p_mod_def = mduv3x0p_def + {'CONFIG_MCU_AUDIO_MOD': ''}

##
## TYT MD-9600
##
md9600_src = ['platform/targets/MD-9600/platform.c',
              'platform/targets/MD-9600/hwconfig.c',
              'platform/drivers/GPS/gps_stm32.cpp',
              'platform/drivers/GPS/nmea_rbuf.c',
              'platform/drivers/display/ST7567_MD9600.c',
              'platform/drivers/keyboard/keyboard_MD9600.c',
              'platform/drivers/backlight/backlight_MDx.c',
              'platform/drivers/chSelector/chSelector_MD9600.c',
              'platform/drivers/baseband/radio_MD9600.cpp',
              'platform/drivers/CPS/cps_io_native_MD9600.c']

md9600_inc = ['platform/targets/MD-9600']
md9600_def = {'PLATFORM_MD9600': ''}

md9600_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
md9600_inc += openrtx_inc + stm32f405_inc
md9600_def += openrtx_def + stm32f405_def

##
## Radioddity GD-77
##
gd77_src = []
gd77_inc = []
gd77_def = {'PLATFORM_GD77': ''}

gd77_src += openrtx_src + mk22fn512_src + ui_src_default + gdx_src
gd77_inc += openrtx_inc + mk22fn512_inc + gdx_inc
gd77_def += openrtx_def + mk22fn512_def

##
## Baofeng DM-1801
##
dm1801_src = []
dm1801_inc = []
dm1801_def = {'PLATFORM_DM1801': ''}

dm1801_src += openrtx_src + mk22fn512_src + ui_src_default + gdx_src
dm1801_inc += openrtx_inc + mk22fn512_inc + gdx_inc
dm1801_def += openrtx_def + mk22fn512_def

##
## Module 17
##
mod17_src = ['platform/targets/Module17/platform.c',
             'platform/drivers/display/display_Mod17.c',
             'platform/drivers/display/SH110x_Mod17.c',
             'platform/drivers/display/SSD1309_Mod17.c',
             'platform/drivers/keyboard/keyboard_Mod17.c',
             'platform/drivers/NVM/nvmem_Mod17.c',
             'platform/drivers/NVM/block_flags.c',
             'platform/drivers/CPS/cps_io_native_Mod17.c',
             'platform/drivers/baseband/radio_Mod17.cpp',
             'platform/drivers/audio/audio_Mod17.c',
             'platform/drivers/audio/MAX9814_Mod17.cpp',
             'platform/drivers/baseband/MCP4551.c']

mod17_inc = ['platform/targets/Module17']
mod17_def = {'PLATFORM_MOD17': ''}

mod17_src += openrtx_src + stm32f405_src + ui_src_module17
mod17_inc += openrtx_inc + stm32f405_inc
mod17_def += openrtx_def + stm32f405_def

##
## Connect Systems CS70000
##
cs7000_src = ['platform/drivers/NVM/nvmem_CS7000.c',
             'platform/drivers/NVM/W25Qx.c',
             'platform/drivers/NVM/eeep.c',
             'platform/drivers/stubs/cps_io_stub.c',
             'platform/drivers/baseband/AK2365A.c',
             'platform/drivers/baseband/SKY72310.c',
             'platform/drivers/baseband/HR_C6000.cpp',
             'platform/drivers/baseband/HR_Cx000.cpp',
             'platform/drivers/baseband/HR_C6000_CS7000.cpp',
             'platform/drivers/baseband/radio_CS7000.cpp',
             'platform/drivers/keyboard/keyboard_CS7000.c',
             'platform/drivers/display/ST7735R_CS7000.c',
             'platform/drivers/backlight/backlight_CS7000.c',
             'platform/drivers/audio/Cx000_dac.cpp',
             'platform/drivers/audio/audio_CS7000.cpp',
             'platform/drivers/GPIO/gpio_shiftReg.c',
             'platform/drivers/SPI/spi_custom.c',
             'platform/drivers/SPI/spi_bitbang.c',
             'platform/drivers/GPS/gps_stm32.cpp',
             'platform/drivers/GPS/nmea_rbuf.c',
             'platform/targets/CS7000/hwconfig.c',
             'platform/targets/CS7000/platform.c']

cs7000_inc = ['platform/targets/CS7000']
cs7000_def = {'PLATFORM_CS7000': '', 'timegm': 'mktime'}

cs7000_src += openrtx_src + stm32f405_src + ui_src_default
cs7000_inc += openrtx_inc + stm32f405_inc
cs7000_def += openrtx_def + stm32f405_def

##
## Connect Systems CS70000-PLUS
##
cs7000p_src = ['platform/drivers/NVM/nvmem_CS7000.c',
               'platform/drivers/NVM/W25Qx.c',
               'platform/drivers/NVM/eeep.c',
               'platform/drivers/baseband/HR_C6000.cpp',
               'platform/drivers/baseband/HR_Cx000.cpp',
               'platform/drivers/baseband/HR_C6000_CS7000.cpp',
               'platform/drivers/baseband/radio_CS7000.cpp',
               'platform/drivers/baseband/AK2365A.c',
               'platform/drivers/baseband/SKY72310.c',
               'platform/drivers/audio/Cx000_dac.cpp',
               'platform/drivers/audio/audio_CS7000.cpp',
               'platform/drivers/stubs/cps_io_stub.c',
               'platform/drivers/display/ST7735R_CS7000.c',
               'platform/drivers/keyboard/keyboard_CS7000.c',
               'platform/drivers/backlight/backlight_CS7000.c',
               'platform/drivers/GPIO/gpio_shiftReg.c',
               'platform/drivers/SPI/spi_custom.c',
               'platform/drivers/SPI/spi_bitbang.c',
               'platform/targets/CS7000-PLUS/hwconfig.c',
               'platform/targets/CS7000-PLUS/platform.c']

cs7000p_inc = ['platform/targets/CS7000-PLUS']
cs7000p_def = {'PLATFORM_CS7000P': '', 'timegm': 'mktime'}

cs7000p_src += openrtx_src + stm32h743_src + miosix_cm7_src + ui_src_default
cs7000p_inc += openrtx_inc + stm32h743_inc + miosix_cm7_inc
cs7000p_def += openrtx_def + stm32h743_def + miosix_cm7_def

##
## Baofeng DM-1701
##
dm1701_src = ['platform/targets/DM-1701/platform.c',
              'platform/targets/DM-1701/hwconfig.c',
              'platform/drivers/keyboard/keyboard_DM1701.c',
              'platform/drivers/CPS/cps_io_native_MDUV3x0.c',
              'platform/drivers/display/HX8353_MD3x.cpp',
              'platform/drivers/backlight/backlight_MDx.c',
              'platform/drivers/chSelector/chSelector_UV3x0.c',
              'platform/drivers/audio/Cx000_dac.cpp',
              'platform/drivers/baseband/radio_UV3x0.cpp',
              'platform/drivers/baseband/AT1846S_UV3x0.cpp',
              'platform/drivers/baseband/HR_C6000_UV3x0.cpp']

dm1701_inc = ['platform/targets/DM-1701']
dm1701_def = {'PLATFORM_DM1701': '', 'timegm': 'mktime'}

dm1701_src += openrtx_src + stm32f405_src + ui_src_default + mdx_src
dm1701_inc += openrtx_inc + stm32f405_inc
dm1701_def += openrtx_def + stm32f405_def

##
## Radtel RT-4D
##

rt4d_src = ['platform/drivers/NVM/nvmem_rt4d.c',
            'platform/drivers/NVM/W25Qx.c',
            'platform/targets/RT-4D/platform.c',
            'platform/drivers/backlight/backlight_RT4D.c',
            'platform/drivers/stubs/audio_stub.c',
            'platform/drivers/CPS/cps_io_native_RT4D.c',
            'platform/drivers/display/display_rt4d.c',
            'platform/drivers/keyboard/keyboard_rt4d.c',
            'platform/drivers/stubs/radio_stub.c',
            'platform/drivers/SPI/spi_custom.c',
            'platform/drivers/SPI/spi_bitbang.c',
            'platform/targets/RT-4D/hwconfig.c']
rt4d_inc = ['platform/targets/RT-4D']
# No voice prompts in the image: its flash is full, and it has no audio driver
rt4d_def = {'PLATFORM_RT4D': '', 'CONFIG_VP_NO_IMAGE': ''}

rt4d_src += openrtx_src + at32f423_src + ui_src_default
rt4d_inc += openrtx_inc + at32f423_inc
rt4d_def += openrtx_def + at32f423_def

##
## -------------------------- Compilation arguments ----------------------------
##

linux_c_args         = linux_c_args
linux_cpp_args       = linux_cpp_args
linux_small_c_args   = linux_c_args
linux_small_cpp_args = linux_cpp_args
linux_mod17_c_args   = linux_c_args
linux_mod17_cpp_args = linux_cpp_args

foreach k, v : linux_default_def
  if v == ''
    linux_c_args   += '-D@0@'.format(k)
    linux_cpp_args += '-D@0@'.format(k)
  else
    linux_c_args   += '-D@0@=@1@'.format(k, v)
    linux_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

foreach k, v : linux_small_def
  if v == ''
    linux_small_c_args   += '-D@0@'.format(k)
    linux_small_cpp_args += '-D@0@'.format(k)
  else
    linux_small_c_args   += '-D@0@=@1@'.format(k, v)
    linux_small_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

foreach k, v : linux_mod17_def
  if v == ''
    linux_mod17_c_args   += '-D@0@'.format(k)
    linux_mod17_cpp_args += '-D@0@'.format(k)
  else
    linux_mod17_c_args   += '-D@0@=@1@'.format(k, v)
    linux_mod17_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

md3x0_args = []
foreach k, v : md3x0_def
  if v == ''
    md3x0_args += '-D@0@'.format(k)
  else
    md3x0_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mduv3x0_args = []
foreach k, v : mduv3x0_def
  if v == ''
    mduv3x0_args += '-D@0@'.format(k)
  else
    mduv3x0_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mduv3x0p_args = []
foreach k, v : mduv3x0p_def
  if v == ''
    mduv3x0p_args += '-D@0@'.format(k)
  else
    mduv3x0p_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mduv3x0_mod_args = []
foreach k, v : mduv3x0_mod_def
  if v == ''
    mduv3x0_mod_args += '-D@0@'.format(k)
  else
    mduv3x0_mod_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mduv3x0p_mod_args = []
foreach k, v : mduv3x0p_mod_def
  if v == ''
    mduv3x0p_mod_args += '-D@0@'.format(k)
  else
    mduv3x0p_mod_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

gd77_args = []
foreach k, v : gd77_def
  if v == ''
    gd77_args += '-D@0@'.format(k)
  else
    gd77_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

dm1801_args = []
foreach k, v : dm1801_def
  if v == ''
    dm1801_args += '-D@0@'.format(k)
  else
    dm1801_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

md9600_args = []
foreach k, v : md9600_def
  if v == ''
    md9600_args += '-D@0@'.format(k)
  else
    md9600_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

mod17_args = []
foreach k, v : mod17_def
  if v == ''
    mod17_args += '-D@0@'.format(k)
  else
    mod17_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

cs7000_args = []
foreach k, v : cs7000_def
  if v == ''
    cs7000_args += '-D@0@'.format(k)
  else
    cs7000_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

cs7000p_args = []
foreach k, v : cs7000p_def
  if v == ''
    cs7000p_args += '-D@0@'.format(k)
  else
    cs7000p_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

dm1701_args = []
foreach k, v : dm1701_def
  if v == ''
    dm1701_args += '-D@0@'.format(k)
  else
    dm1701_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

rt4d_args = []
foreach k, v : rt4d_def
  if v == ''
    rt4d_args += '-D@0@'.format(k)
  else
    rt4d_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

linux_opts = {
  'sources'            : linux_default_src,
  'include_directories': linux_inc,
  'dependencies'       : [sdl_dep, threads_dep, codec2_dep, littlefs_dep,
                          settings_gen_dep],
  'c_args'             : linux_c_args,
  'cpp_args'           : linux_cpp_args,
  'link_args'          : linux_l_args
}

linux_small_opts = {
    'sources'            : linux_default_src,
    'include_directories': linux_inc,
    'dependencies'       : [sdl_dep, threads_dep, codec2_dep, littlefs_dep,
                          settings_gen_dep],
    'c_args'             : linux_small_c_args,
    'cpp_args'           : linux_small_cpp_args,
    'link_args'          : linux_l_args
}

linux_mod17_opts = {
    'sources'            : linux_mod17_src,
    'include_directories': linux_inc,
    'dependencies'       : [sdl_dep, threads_dep, codec2_dep, littlefs_dep,
                          settings_gen_dep],
    'c_args'             : linux_mod17_c_args,
    'cpp_args'           : linux_mod17_cpp_args,
    'link_args'          : linux_l_args
}

md3x0_opts = {
  'sources'            : md3x0_src,
  'include_directories': md3x0_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : md3x0_args,
  'cpp_args'           : md3x0_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

# newlib has a printf family without %f, %e and %g, 15 KB smaller. Nothing
# in this firmware prints a floating point number: test_printf_formats.py
integer_printf_args = ['-Wl,-u,iprintf,-u,fiprintf,-u,sniprintf,-u,vsniprintf',
                       '-Wl,--defsym=printf=iprintf',
                       '-Wl,--defsym=fprintf=fiprintf',
                       '-Wl,--defsym=snprintf=sniprintf',
                       '-Wl,--defsym=vsnprintf=vsniprintf']

mduv3x0_opts = {
  'sources'            : mduv3x0_src,
  'include_directories': mduv3x0_inc,
  'dependencies'       : [codec2_dep, openambe_dep, littlefs_dep,
                          settings_gen_dep],
  'c_args'             : mduv3x0_args,
  'cpp_args'           : mduv3x0_args,
  # Settings are files here: no sector of the MCU flash for them
  'link_args'          : ['-Wl,--defsym=_settings_in_files=1',
                          '-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
                         + integer_printf_args
}

mduv3x0p_opts = mduv3x0_opts + {
  'c_args'             : mduv3x0p_args,
  'cpp_args'           : mduv3x0p_args,
}

mduv3x0_mod_opts = mduv3x0_opts + {
  'c_args'             : mduv3x0_mod_args,
  'cpp_args'           : mduv3x0_mod_args,
}

mduv3x0p_mod_opts = mduv3x0_opts + {
  'c_args'             : mduv3x0p_mod_args,
  'cpp_args'           : mduv3x0p_mod_args,
}

gd77_opts = {
  'sources'            : gd77_src,
  'include_directories': gd77_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : gd77_args,
  'cpp_args'           : gd77_args,
  'link_args'          : ['-Wl,-T../platform/mcu/MK22FN512xxx12/linker_script.ld']
}

dm1801_opts = {
  'sources'            : dm1801_src,
  'include_directories': dm1801_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : dm1801_args,
  'cpp_args'           : dm1801_args,
  'link_args'          : ['-Wl,-T../platform/mcu/MK22FN512xxx12/linker_script.ld']
}

md9600_opts = {
  'sources'            : md9600_src,
  'include_directories': md9600_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : md9600_args,
  'cpp_args'           : md9600_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

mod17_opts = {
  'sources'            : mod17_src,
  'include_directories': mod17_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : mod17_args,
  'cpp_args'           : mod17_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/stm32_1m+192k_rom.ld']
}

rt4d_opts = {
  'sources'            : rt4d_src,
  'include_directories': rt4d_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : rt4d_args,
  'cpp_args'           : rt4d_args,
  'link_args'          : ['-Wl,-T../platform/mcu/AT32F423/linker_script.ld',
                          '-Wl,--print-memory-usage'],
}

ttwrplus_opts = {
  'sources'            : ['CMakeLists.txt'],
  'include_directories': [],
  'dependencies'       : [codec2_dep],
  'c_args'             : [],
  'cpp_args'           : [],
  'link_args'          : [],
}

cs7000_opts = {
  'sources'            : cs7000_src,
  'include_directories': cs7000_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : cs7000_args,
  'cpp_args'           : cs7000_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/stm32_1m+192k_rom.ld']
}

cs7000p_opts = {
  'sources'            : cs7000p_src,
  'include_directories': cs7000p_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : cs7000p_args,
  'cpp_args'           : cs7000p_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32H7xx/linker_script_cs7000p.ld',
                          '-Wl,--print-memory-usage']
}

dm1701_opts = {
  'sources'            : dm1701_src,
  'include_directories': dm1701_inc,
  'dependencies'       : [codec2_dep],
  'c_args'             : dm1701_args,
  'cpp_args'           : dm1701_args,
  'link_args'          : ['-Wl,-T../platform/mcu/STM32F4xx/linker_script_MDx.ld']
}

##
## ---------------------------- Compilation targets ----------------------------
##

targets = [
  {
    'name'     : 'linux',
    'opts'     : linux_opts,
    'flashable': false,
    'cpu'      : 'linux'
  },
  {
    'name'     : 'linux_smallscreen',
    'opts'     : linux_small_opts,
    'flashable': false,
    'cpu'      : 'linux'
  },
  {
    'name'     : 'linux_mod17',
    'opts'     : linux_mod17_opts,
    'flashable': false,
    'cpu'      : 'linux'
  },
  {
    'name'     : 'md3x0',
    'opts'     : md3x0_opts,
    'flashable': true,
    'wrap'     : 'MD380',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mduv3x0',
    'opts'     : mduv3x0_opts,
    'flashable': true,
    'wrap'     : 'UV3X0',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mduv3x0p',
    'opts'     : mduv3x0p_opts,
    'flashable': true,
    'wrap'     : 'UV3X0',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mduv3x0_mod',
    'opts'     : mduv3x0_mod_opts,
    'flashable': true,
    'wrap'     : 'UV3X0',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mduv3x0p_mod',
    'opts'     : mduv3x0p_mod_opts,
    'flashable': true,
    'wrap'     : 'UV3X0',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'gd77',
    'opts'     : gd77_opts,
    'flashable': true,
    'wrap'     : 'GD-77',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'dm1801',
    'opts'     : dm1801_opts,
    'flashable': true,
    'wrap'     : 'DM-1801',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'md9600',
    'opts'     : md9600_opts,
    'flashable': true,
    'wrap'     : 'MD9600',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'mod17',
    'opts'     : mod17_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': ' ',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'rt4d',
    'opts'     : rt4d_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': ' ',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'ttwrplus',
    'opts'     : ttwrplus_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': ' ',
    'cpu'      : 'lx7'
  },
  {
    'name'     : 'cs7000',
    'opts'     : cs7000_opts,
    'flashable': true,
    'wrap'     : 'cs7000',
    'load_addr': '0x08000000',
    'cpu'      : 'cm4'
  },
  {
    'name'     : 'cs7000p',
    'opts'     : cs7000p_opts,
    'flashable': true,
    'wrap'     : ' ',
    'load_addr': '0x08100000',
    'cpu'      : 'cm7'
  },
  {
    'name'     : 'dm1701',
    'opts'     : dm1701_opts,
    'flashable': true,
    'wrap'     : 'DM1701',
    'load_addr': '0x0800C000',
    'cpu'      : 'cm4'
  },
]

radio_tool  = find_program('radio_tool')
bin2sgl     = find_program('scripts/bin2sgl.py',               required:false, disabler:true)
objcopy     = find_program('objcopy',                          required:false, disabler:true)
gd77_loader = find_program('scripts/gd-77_firmware_loader.py', required:false, disabler:true)
dfu_util    = find_program('dfu-util',                         required:false, disabler:true)
west        = find_program('west',                             required:false, disabler:true)
uf2conv     = find_program('scripts/uf2conv.py',               required:false, disabler:true)
dfu_convert = find_program('scripts/dfu-convert.py',           required:false, disabler:true)
cs7000_wrap = find_program('scripts/cs7000_wrap.py',           required:false, disabler:true)

cm4_targets = []
cm7_targets = []
linux_targets = []

foreach t : targets

  name = 'openrtx_'+t['name']

  # ttwrplus is a Zephyr target, we compile it using west and package it in uf2 format
  if name == 'openrtx_ttwrplus'

      if build_machine.system() == 'windows'

          txt = custom_target('Copy CMakeLists.txt',
                              input            : 'CMakeLists.txt',
                              output           : 'CMakeLists.txt',
                              command          : ['xcopy', '@INPUT@', '@OUTPUT@'],
                              install          : false,
                              build_by_default : true)
      else  # Unix-like OS that has cp

          txt = custom_target('Copy CMakeLists.txt',
                              input            : 'CMakeLists.txt',
                              output           : 'CMakeLists.txt',
                              command          : ['cp', '@INPUT@', '@OUTPUT@'],
                              install          : false,
                              build_by_default : true)
      endif


      bin = custom_target(name,
                          input   : txt,
                          output  : name+'_bin',
                          command : [west,
                                    'build',
                                    '-b', 'ttwrplus',
                                    '-d', '.', '..'])

      uf2 = custom_target(name+'_uf2',
                          input   : bin,
                          output  : name+'.uf2',
                          command : [uf2conv,
                                    'zephyr/zephyr.bin',
                                    '-c',
                                    '-f', 'ESP32S3',
                                    '-b', '0x0',
                                    '-o', '@OUTPUT@'])

      custom_target(name+'_flash',
                    input   : uf2,
                    output  : name+'_flash',
                    command : [uf2conv, '-D', '@INPUT@'])

  else

    target_opts = t['opts']
    exe = executable(name,
                     sources             : target_opts['sources'] + main_src,
                     include_directories : target_opts['include_directories'],
                     dependencies        : target_opts['dependencies'],
                     c_args              : target_opts['c_args'],
                     cpp_args            : target_opts['cpp_args'],
                     link_args           : target_opts['link_args'])
    if t['flashable']

      bin = custom_target(name+'_bin',
                          output  : name+'_bin',
                          input   : exe,
                          command : [objcopy, '-O', 'binary', '@INPUT@', '@OUTPUT@'])

      # Handle GD77 custom wrapping and flashing tools
      if name == 'openrtx_gd77' or name == 'openrtx_dm1801'

        wrap = custom_target(name+'_wrap',
                              output  : name+'_bin.sgl',
                              input   : bin,
                              command : [bin2sgl,
                                        '--in', '@INPUT@',
                                        '--out', '@OUTPUT@',
                                        '--mode', t['wrap']])

        custom_target(name+'_flash',
                      input   : wrap,
                      output  : name+'_flash',
                      command : [gd77_loader, '-f', '@INPUT@', '-m', t['wrap']])

      # Module17 uses dfu-tool for flashing
      elif name == 'openrtx_mod17'

        custom_target(name+'_flash',
                      input   : bin,
                      output  : name+'_flash',
                      command : [dfu_util,
                                 '-d', '0483:df11',
                                 '-a', '0',
                                 '-D', '@INPUT@',
                                 '-s', '0x08000000'])

      elif name == 'openrtx_cs7000' or name == 'openrtx_cs7000p'

        custom_target(name+'_dfu',
                      output  : name+'_dfu',
                      input   : bin,
                      command : [dfu_convert, '-b', t['load_addr']+':@INPUT@', '@OUTPUT@'])

        custom_target(name+'_wrap',
                      output  : name+'_wrap',
                      input   : bin,
                      command : [cs7000_wrap, '@INPUT@', '@OUTPUT@'])

        custom_target(name+'_flash',
                      input   : bin,
                      output  : name+'_flash',
                      command : [dfu_util,
                                 '-d', '0483:df11',
                                 '-a', '0',
                                 '-D', '@INPUT@',
                                 '-s', t['load_addr']])
      else

        wrap = custom_target(name+'_wrap',
                             output  : name+'_wrap',
                             input   : bin,
                             command : [radio_tool,
                                        '--wrap',
                                        '-o', '@OUTPUT@',
                                        '-r', t['wrap'],
                                        '-s', t['load_addr']+':@INPUT@'])

        custom_target(name+'_flash',
                      input   : wrap,
                      output  : name+'_flash',
                      command : [radio_tool, '-d', '0', '-f', '-i', '@INPUT@'])

      endif

    endif

    if t['cpu'] == 'cm4'
      cm4_targets += exe
    elif t['cpu'] == 'cm7'
      cm7_targets += exe
    elif t['cpu'] == 'linux'
      linux_targets += exe
    endif

  endif
endforeach

cm4 = alias_target('cm4', cm4_targets)
cm7 = alias_target('cm7', cm7_targets)
linux = alias_target('linux', linux_targets)

##
## ----------------------------------- Unit Tests ------------------------------
##

unit_test_core_opts = {
  'c_args'             : linux_c_args,
  'cpp_args'           : linux_cpp_args,
  'include_directories': linux_inc,
  'dependencies'       : [sdl_dep, threads_dep, codec2_dep, littlefs_dep,
                          settings_gen_dep]}

# Options of a test which lists all of its sources
own_test_opts = unit_test_core_opts + {
  'dependencies'       : unit_test_core_opts['dependencies'] + [catch2_dep],
  'link_args'          : linux_l_args}

# All other tests get the whole core, compiled once, through their options.
# One which needs it compiled otherwise takes own_test_opts and
# unit_test_core_src
unit_test_core_src = linux_src + ui_src_default
unit_test_core = static_library('unit_test_core',
                                sources : unit_test_core_src,
                                kwargs  : unit_test_core_opts)
unit_test_opts = own_test_opts + {
  'objects'            : unit_test_core.extract_all_objects(recursive : false)}
unit_test_src = []

voice_prompts_embedded_test = executable('voice_prompts_embedded_test',
  sources : ['openrtx/src/core/voicePrompts.c',
             'openrtx/src/core/voice_data.c',
             'tests/unit/voice_prompts.cpp'],
  c_args : ['-ffunction-sections', '-fdata-sections', '-std=gnu17',
            '-Dsniprintf=snprintf'],
  cpp_args : ['-ffunction-sections', '-fdata-sections', '-std=c++14'],
  include_directories : linux_inc,
  dependencies : [catch2_dep, threads_dep],
  link_args : ['-Wl,--gc-sections'])

voice_prompts_filesystem_test = executable('voice_prompts_filesystem_test',
  sources : ['openrtx/src/core/voicePrompts.c',
             'openrtx/src/core/voice_data.c',
             'tests/unit/voice_prompts.cpp'],
  c_args : ['-ffunction-sections', '-fdata-sections', '-std=gnu17',
            '-Dsniprintf=snprintf', '-DVP_USE_FILESYSTEM'],
  cpp_args : ['-ffunction-sections', '-fdata-sections', '-std=c++14',
              '-DVP_USE_FILESYSTEM'],
  include_directories : linux_inc,
  dependencies : [catch2_dep, threads_dep],
  link_args : ['-Wl,--gc-sections'])

thread_watch_test = executable('thread_watch_test',
                               sources : ['tests/unit/thread_watch.c',
                                          'tests/unit/thread_watch.cpp',
                                          'openrtx/src/core/trace.c'],
                               kwargs : own_test_opts)

rx_filter_test = executable('rx_filter_test',
                            sources : unit_test_src + ['tests/unit/rx_filter.cpp'],
                            kwargs  : unit_test_opts)

fm_rx_filter_test = executable('fm_rx_filter_test',
                               sources : ['openrtx/src/core/fm_rx_filter.c',
                                          'tests/unit/fm_rx_filter.cpp'],
                               kwargs  : own_test_opts)

converter_test = executable('converter_test',
                            sources : unit_test_src + ['tests/unit/converter.cpp'],
                            kwargs  : unit_test_opts)

noise_squelch_test = executable('noise_squelch_test',
                                sources : unit_test_src + ['tests/unit/noise_squelch.cpp'],
                                kwargs  : unit_test_opts)

audio_rate_test = executable('audio_rate_test',
                             sources : unit_test_src + ['tests/unit/audio_rate.cpp'],
                             kwargs  : unit_test_opts)

usb_sound_test = executable('usb_sound_test',
                            sources : unit_test_src + ['tests/unit/usb_sound.cpp'],
                            kwargs  : unit_test_opts)

m17_golay_test = executable('m17_golay_test',
                            sources : unit_test_src + ['tests/unit/M17_golay.cpp'],
                            kwargs  : unit_test_opts)

m17_viterbi_test = executable('m17_viterbi_test',
                               sources : unit_test_src + ['tests/unit/M17_viterbi.cpp'],
                               kwargs  : unit_test_opts)

m17_callsign_test = executable('m17_callsign_test',
                      sources : unit_test_src + ['tests/unit/M17_callsign.cpp'],
                      kwargs  : unit_test_opts)

m17_metatext_test = executable('m17_metatext_test',
                      sources : unit_test_src + ['tests/unit/M17_metatext.cpp'],
                      kwargs  : unit_test_opts)
                 
# Test signals shared by the M17 tests (tests/platform/M17Signal.hpp)
m17_signal_src = ['tests/platform/NoisyChannel.cpp', 'tests/platform/M17Signal.cpp']
fm_copy_src = ['tests/platform/FmCopy.cpp']
m17_signal_inc = linux_inc + ['tests/platform']

m17_demodulator_test = executable('m17_demodulator_test',
                            sources: unit_test_src + m17_signal_src + fm_copy_src + ['tests/unit/M17_demodulator.cpp'],
                            kwargs: unit_test_opts + {'include_directories' : m17_signal_inc})

m17_bundle_test = executable('m17_bundle_test',
                             sources: unit_test_src
                                      + ['tests/unit/M17_bundle.cpp'],
                             kwargs: unit_test_opts)

m17_arq_test = executable('m17_arq_test',
                          sources: unit_test_src + ['tests/unit/M17_arq.cpp'],
                          kwargs: unit_test_opts)

m17_speed_test = executable('m17_speed_test',
                            sources: unit_test_src + ['tests/unit/M17_speed.cpp'],
                            kwargs: unit_test_opts)

m17_fast_test = executable('m17_fast_test',
                           sources: unit_test_src + m17_signal_src + ['tests/unit/M17_fast.cpp'],
                           kwargs: unit_test_opts + {'include_directories' : m17_signal_inc})

m17_rrc_test = executable('m17_rrc_test',
                          sources: unit_test_src + ['tests/unit/M17_rrc.cpp'],
                          kwargs: unit_test_opts)

cps_test = executable('cps_test',
                      sources : unit_test_src + ['tests/unit/cps.cpp'],
                      kwargs  : unit_test_opts)

linux_inputStream_test = executable('linux_inputStream_test',
                                    sources : unit_test_src + ['tests/unit/linux_inputStream_test.cpp'],
                                    kwargs  : unit_test_opts)

minmea_conversion_test = executable('minmea_conversion_test',
                                     sources : unit_test_src + ['tests/unit/convert_minmea_coord.cpp'],
                                     kwargs  : unit_test_opts)

ui_check_standby_test = executable('ui_check_standby_test',
                                    sources : unit_test_src + ['tests/unit/ui_check_standby.cpp'],
                                    kwargs  : unit_test_opts)

rtx_request_test = executable('rtx_request_test',
                              sources : unit_test_src + ['tests/unit/rtx_request.cpp'],
                              kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=getTick']})

own_channel_test = executable('own_channel_test',
                              sources : unit_test_src + ['tests/unit/own_channel.cpp'],
                              kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=getTick']})

m17_sms_test = executable('m17_sms_test',
                          sources : unit_test_src + ['tests/unit/M17_sms.cpp'],
                          kwargs  : unit_test_opts)

m17_packet_test = executable('m17_packet_test',
                              sources : unit_test_src + ['tests/unit/M17_packet.cpp'],
                              kwargs  : unit_test_opts)

m17_bert_test = executable('m17_bert_test',
                           sources : unit_test_src + ['tests/unit/M17_bert.cpp'],
                           kwargs  : unit_test_opts)

dsp_oversampling_test = executable('dsp_oversampling_test',
                                    sources : unit_test_src + ['tests/unit/dsp_oversampling.cpp'],
                                    kwargs  : unit_test_opts)

dsp_dcblock_test = executable('dsp_dcblock_test',
                              sources : unit_test_src + ['tests/unit/dsp_dcblock.cpp'],
                              kwargs  : unit_test_opts)

gfx_text_test = executable('gfx_text_test',
                            sources : unit_test_src + ['tests/unit/gfx_text.cpp'],
                            kwargs  : unit_test_opts)

audio_codec_test_src = []
foreach src : unit_test_core_src
  if src != 'openrtx/src/core/memory_profiling.cpp'
    audio_codec_test_src += src
  endif
endforeach
# The DMR worker's embedded priority is not defined by the Linux target.
audio_codec_test = executable('audio_codec_test',
                              sources : audio_codec_test_src + ['tests/unit/audio_codec.cpp',
                                                               'openrtx/src/core/dmr_codec.c'],
                              kwargs  : own_test_opts + {
                                'c_args' : linux_c_args + ['-DTHREAD_PRIO_HIGH=1']})

pocsag_test = executable('pocsag_test',
                         sources : unit_test_src + ['tests/unit/pocsag.cpp'],
                         kwargs  : unit_test_opts)

ook_test = executable('ook_test',
                       sources : unit_test_src + ['tests/unit/ook.cpp'],
                       kwargs  : unit_test_opts)

ax25_test = executable('ax25_test',
                       sources : unit_test_src + ['tests/unit/ax25.cpp'],
                       kwargs  : unit_test_opts)

ambe_golay_test = executable('ambe_golay_test',
                             sources : ['tests/unit/ambe_golay.cpp'],
                             cpp_args : ['-std=c++14'],
                             dependencies : [catch2_dep, openambe_dep])

ambe_voice_test = executable('ambe_voice_test',
                             sources : ['tests/unit/ambe_voice.cpp',
                                        'platform/drivers/audio/ambe_open.cpp'],
                             cpp_args : ['-std=c++14'],
                             include_directories : openrtx_inc,
                             dependencies : [catch2_dep, openambe_dep])

reed_solomon_test = executable('reed_solomon_test',
                               sources : unit_test_src + ['tests/unit/reed_solomon.cpp'],
                               kwargs  : unit_test_opts)

aprs_fec_test = executable('aprs_fec_test',
                           sources : unit_test_src + ['tests/unit/aprs_fec.cpp'],
                           kwargs  : unit_test_opts)

il2p_receiver_test = executable('il2p_receiver_test',
                                sources : unit_test_src + ['tests/unit/il2p_receiver.cpp'],
                                kwargs  : unit_test_opts)

rs41_test = executable('rs41_test',
                       sources : unit_test_src + ['tests/unit/rs41.cpp'],
                       kwargs  : unit_test_opts)

same_test = executable('same_test',
                       sources : unit_test_src + ['tests/unit/same.cpp'],
                       kwargs  : unit_test_opts)

# Signals written by scripts/gen_signals.py, which shares no code with this
signal_test_opts = unit_test_opts + {
  'cpp_args' : linux_cpp_args + ['-DSIGNAL_DIR="' + meson.project_source_root()
                                 / 'tests/unit/assets/signals' + '"']}

dsc_test = executable('dsc_test',
                      sources : unit_test_src + ['tests/unit/dsc.cpp'],
                      kwargs  : signal_test_opts)

beacon406_test = executable('beacon406_test',
                            sources : unit_test_src + ['tests/unit/beacon406.cpp'],
                            kwargs  : signal_test_opts)

dfm_test = executable('dfm_test',
                      sources : unit_test_src + ['tests/unit/dfm.cpp'],
                      kwargs  : signal_test_opts)

flex_test = executable('flex_test',
                      sources : unit_test_src + ['tests/unit/flex.cpp'],
                      kwargs  : signal_test_opts)

sonde_rx_test = executable('sonde_rx_test',
                           sources : unit_test_src + ['tests/unit/sonde_rx.cpp'],
                           kwargs  : unit_test_opts)

aprs_test = executable('aprs_test',
                       sources : unit_test_src + ['tests/unit/aprs.cpp'],
                       kwargs  : unit_test_opts)

aprs_stations_test = executable('aprs_stations_test',
                                sources : unit_test_src + ['tests/unit/aprs_stations.cpp'],
                                kwargs  : unit_test_opts)

aprs_digi_test = executable('aprs_digi_test',
                            sources : unit_test_src + ['tests/unit/aprs_digi.cpp'],
                            kwargs  : unit_test_opts)

tone_tail_test = executable('tone_tail_test',
                            sources : unit_test_src + ['tests/unit/tone_tail.cpp'],
                            kwargs  : unit_test_opts)

auto_tx_test = executable('auto_tx_test',
                          sources : unit_test_src + ['tests/unit/auto_tx.cpp'],
                          kwargs  : unit_test_opts)

lone_worker_test = executable('lone_worker_test',
                              sources : unit_test_src + ['tests/unit/lone_worker.cpp'],
                              kwargs  : unit_test_opts)

data_heard_test = executable('data_heard_test',
                             sources : unit_test_src + ['tests/unit/data_heard.cpp'],
                             kwargs  : unit_test_opts)

crash_event_test = executable('crash_event_test',
                              sources : unit_test_src + ['tests/unit/crash_event.cpp'],
                              kwargs  : unit_test_opts)

ui_menu_help_test = executable('ui_menu_help_test',
                               sources : unit_test_src + ['tests/unit/ui_menu_help.cpp'],
                               kwargs  : unit_test_opts)

callsign_id_test = executable('callsign_id_test',
                              sources : unit_test_src + ['tests/unit/callsign_id.cpp'],
                              kwargs  : unit_test_opts)

mic_comp_test = executable('mic_comp_test',
                           sources : unit_test_src + ['tests/unit/mic_comp.cpp'],
                           kwargs  : unit_test_opts)

voice_level_test = executable('voice_level_test',
                              sources : unit_test_src + ['tests/unit/voice_level.cpp'],
                              kwargs  : unit_test_opts)

dmr_roam_test = executable('dmr_roam_test',
                           sources : unit_test_src + ['tests/unit/dmr_roam.cpp'],
                           kwargs  : unit_test_opts)

msg_delivery_test = executable('msg_delivery_test',
                               sources : unit_test_src + ['tests/unit/msg_delivery.cpp'],
                               kwargs  : unit_test_opts)

aprs_auto_test = executable('aprs_auto_test',
                            sources : unit_test_src + ['tests/unit/aprs_auto.cpp'],
                            kwargs  : unit_test_opts)

aprs_beacon_test = executable('aprs_beacon_test',
                              sources : unit_test_src + ['tests/unit/aprs_beacon.cpp'],
                              kwargs  : unit_test_opts)

aprs_away_test = executable('aprs_away_test',
                            sources : unit_test_src + ['tests/unit/aprs_away.cpp'],
                            kwargs  : unit_test_opts)

ax25_modulator_test = executable('ax25_modulator_test',
                                 sources : unit_test_src + ['tests/unit/ax25_modulator.cpp'],
                                 kwargs  : unit_test_opts)

hell_dtmf_test = executable('hell_dtmf_test',
                            sources : unit_test_src + ['tests/unit/hell_dtmf.cpp'],
                            kwargs  : unit_test_opts)

cw_test = executable('cw_test',
                      sources : unit_test_src + ['tests/unit/cw.cpp'],
                      kwargs  : unit_test_opts)

sstv_test = executable('sstv_test',
                        sources : unit_test_src + ['tests/unit/sstv.cpp'],
                        kwargs  : unit_test_opts)

sstv_rx_test = executable('sstv_rx_test',
                          sources : unit_test_src + ['tests/unit/sstv_rx.cpp'],
                          kwargs  : unit_test_opts)

memprof_test = executable('memprof_test',
                          sources : ['openrtx/src/core/memory_profiling.cpp',
                                     'tests/unit/memory_profiling.cpp'],
                          cpp_args : ['-D_MIOSIX'],
                          include_directories : include_directories(
                            'tests/unit/memprof_mock', 'openrtx/include'),
                          dependencies : [catch2_dep, threads_dep])

m17_refused_test = executable('m17_refused_test',
                              sources : unit_test_src + ['tests/unit/M17_refused.cpp'],
                              kwargs  : unit_test_opts)

# This one has a modulator and a demodulator of its own
m17_net_core = []
foreach src : unit_test_core_src
  if src not in ['openrtx/src/protocols/M17/Demodulator.cpp',
                 'openrtx/src/protocols/M17/Modulator.cpp']
    m17_net_core += src
  endif
endforeach
m17_net_test = executable('m17_net_test',
                          sources : ['tests/unit/M17_net.cpp'],
                          objects : unit_test_core.extract_objects(m17_net_core),
                          kwargs  : own_test_opts + {
                            'link_args' : linux_l_args + ['-Wl,--wrap=getTick',
                                                          '-Wl,--wrap=rtx_isTransmitting',
                                                          '-Wl,--wrap=rtx_getTxFrequency',
                                                          '-Wl,--wrap=rtx_channelQuiet',
                                                          '-Wl,--wrap=rtx_stopTx',
                                                          '-Wl,--wrap=platform_getPttStatus']})

# Data modes are off on Linux: this test builds the tree with APRS RX on
opmode_heap_def = ['-DCONFIG_APRS', '-DCONFIG_APRS_AUTO', '-DCONFIG_DATA_RX',
                   '-DCONFIG_RTTY', '-DCONFIG_POCSAG', '-DCONFIG_SONDE',
                   '-DCONFIG_PACKET_FAST']
opmode_heap_test = executable('opmode_heap_test',
                              sources             : unit_test_core_src + ['tests/unit/opmode_heap.cpp'],
                              c_args              : linux_c_args + opmode_heap_def,
                              cpp_args            : linux_cpp_args + opmode_heap_def,
                              include_directories : linux_inc,
                              dependencies        : own_test_opts['dependencies'],
                              link_args           : linux_l_args)

aprs_opmode_test = executable('aprs_opmode_test',
                              sources             : unit_test_core_src + ['tests/unit/aprs_opmode.cpp'],
                              c_args              : linux_c_args + opmode_heap_def,
                              cpp_args            : linux_cpp_args + opmode_heap_def,
                              include_directories : linux_inc,
                              dependencies        : own_test_opts['dependencies'],
                              link_args           : linux_l_args + ['-Wl,--wrap=getTick',
                                                                    '-Wl,--wrap=rtx_channelQuiet',
                                                                    '-Wl,--wrap=rtx_getCurrentStatus',
                                                                    '-Wl,--wrap=radio_enableTx'])

beacon_channel_test = executable('beacon_channel_test',
                                 sources             : unit_test_core_src + ['tests/unit/beacon_channel.cpp'],
                                 c_args              : linux_c_args + opmode_heap_def,
                                 cpp_args            : linux_cpp_args + opmode_heap_def,
                                 include_directories : linux_inc,
                                 dependencies        : own_test_opts['dependencies'],
                                 link_args           : linux_l_args + ['-Wl,--wrap=getTick',
                                                                       '-Wl,--wrap=sleepFor'])

# With the modes that are off on Linux
tx_everywhere_def = ['-DCONFIG_APRS', '-DCONFIG_APRS_AUTO', '-DCONFIG_CW',
                     '-DCONFIG_OOK']
tx_everywhere_test = executable('tx_everywhere_test',
                                sources             : unit_test_core_src + ['tests/unit/tx_everywhere.cpp'],
                                c_args              : linux_c_args + tx_everywhere_def,
                                cpp_args            : linux_cpp_args + tx_everywhere_def,
                                include_directories : linux_inc,
                                dependencies        : own_test_opts['dependencies'],
                                link_args           : linux_l_args + ['-Wl,--wrap=getTick',
                                                                      '-Wl,--wrap=sleepFor',
                                                                      '-Wl,--wrap=rtx_channelQuiet',
                                                                      '-Wl,--wrap=rtx_getCurrentStatus'])

sms_history_test = executable('sms_history_test',
                              sources : unit_test_src + ['tests/unit/sms_history.cpp'],
                              kwargs  : unit_test_opts)

hostlink_nvm_test = executable('hostlink_nvm_test',
                               sources : unit_test_src + ['tests/unit/hostlink_nvm.cpp'],
                               kwargs  : unit_test_opts)

m17_decoder_test = executable('m17_decoder_test',
                              sources : unit_test_src + ['tests/unit/M17_decoder.cpp'],
                              kwargs  : unit_test_opts)

w25qx_security_test = executable('w25qx_security_test',
                                 sources : unit_test_src + ['tests/unit/w25qx_security.cpp',
                                                            'platform/drivers/NVM/W25Qx.c'],
                                 kwargs  : unit_test_opts)

parse_decimal_test = executable('parse_decimal_test',
                                sources : unit_test_src + ['tests/unit/parse_decimal.cpp'],
                                kwargs  : unit_test_opts)

satellites_test = executable('satellites_test',
                             sources : unit_test_src + ['tests/unit/satellites.cpp'],
                             kwargs  : unit_test_opts)

map_test = executable('map_test',
                      sources : unit_test_src + ['tests/unit/map.cpp'],
                      kwargs  : unit_test_opts)

radar_test = executable('radar_test',
                        sources : unit_test_src + ['tests/unit/radar.cpp'],
                        kwargs  : unit_test_opts)

battery_log_test = executable('battery_log_test',
                              sources : unit_test_src + ['tests/unit/battery_log.cpp'],
                              kwargs  : unit_test_opts)

theme_auto_test = executable('theme_auto_test',
                             sources : unit_test_src + ['tests/unit/theme_auto.cpp'],
                             kwargs  : unit_test_opts)

volume_test = executable('volume_test',
                         sources : unit_test_src + ['tests/unit/volume.cpp'],
                         kwargs  : unit_test_opts)

safe_start_test = executable('safe_start_test',
                             sources : unit_test_src + ['tests/unit/safe_start.cpp'],
                             kwargs  : unit_test_opts)

idle_off_test = executable('idle_off_test',
                           sources : unit_test_src + ['tests/unit/idle_off.cpp'],
                           kwargs  : unit_test_opts)

fox_history_test = executable('fox_history_test',
                              sources : unit_test_src + ['tests/unit/fox_history.cpp'],
                              kwargs  : unit_test_opts)

qr_test = executable('qr_test',
                     sources : unit_test_src + ['tests/unit/qr.cpp'],
                     kwargs  : unit_test_opts)

audio_spectrum_test = executable('audio_spectrum_test',
                                 sources : unit_test_src + ['tests/unit/audio_spectrum.cpp'],
                                 kwargs  : unit_test_opts)

sun_locator_test = executable('sun_locator_test',
                              sources : unit_test_src + ['tests/unit/sun_locator.cpp'],
                              kwargs  : unit_test_opts)

position_test = executable('position_test',
                           sources : unit_test_src + ['tests/unit/position.cpp'],
                           kwargs  : unit_test_opts)

missed_calls_test = executable('missed_calls_test',
                               sources : unit_test_src + ['tests/unit/missed_calls.cpp'],
                               kwargs  : unit_test_opts)

# What relays by itself, with the radio of tests/unit/relay_radio.hpp and DMR
relay_test_src = ['openrtx/src/core/relay_tx.c',
                  'openrtx/src/core/auto_tx.c',
                  'openrtx/src/core/script_guard.c',
                  'openrtx/src/core/settings_default.c',
                  'openrtx/src/core/settings_table.c',
                  'tests/unit/relay_radio.cpp']
relay_test_opts = own_test_opts + {
  'c_args'             : linux_c_args + ['-DCONFIG_DMR'],
  'cpp_args'           : linux_cpp_args + ['-DCONFIG_DMR']}

hotspot_test = executable('hotspot_test',
                          sources : relay_test_src + ['openrtx/src/core/safe_start.c',
                                                      'openrtx/src/core/hotspot.c',
                                                      'tests/unit/hotspot.cpp'],
                          kwargs  : relay_test_opts)

parrot_test = executable('parrot_test',
                         sources : relay_test_src + ['openrtx/src/core/safe_start.c',
                                                     'openrtx/src/core/parrot.c',
                                                     'tests/unit/parrot.cpp'],
                         kwargs  : relay_test_opts)

gateway_test = executable('gateway_test',
                          sources : relay_test_src + ['openrtx/src/core/safe_start.c',
                                                      'openrtx/src/core/gateway.c',
                                                      'openrtx/src/core/msg_contacts.c',
                                                      'openrtx/src/core/msg_crypt.c',
                                                      'openrtx/src/core/aes256.c',
                                                      'openrtx/src/core/base64.c',
                                                      'openrtx/src/core/text_file.c',
                                                      'openrtx/src/core/csv.c',
                                                      'openrtx/src/protocols/data/sms_history.c',
                                                      'tests/unit/gateway.cpp'],
                          kwargs  : relay_test_opts)

power_cut_test = executable('power_cut_test',
                            sources : unit_test_src + ['tests/unit/power_cut.cpp'],
                            kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=getTick']})

recorder_over_test = executable('recorder_over_test',
                                sources : unit_test_src + ['tests/unit/recorder_over.cpp'],
                                kwargs  : unit_test_opts)

morse_trainer_test = executable('morse_trainer_test',
                                sources : unit_test_src + ['tests/unit/morse_trainer.cpp'],
                                kwargs  : unit_test_opts)

totp_test = executable('totp_test',
                       sources : unit_test_src + ['tests/unit/totp.cpp'],
                       kwargs  : unit_test_opts)

over_report_test = executable('over_report_test',
                              sources : unit_test_src + ['tests/unit/over_report.cpp'],
                              kwargs  : unit_test_opts)

emcom_test = executable('emcom_test',
                        sources : unit_test_src + ['tests/unit/emcom.cpp'],
                        kwargs  : unit_test_opts)

waypoints_test = executable('waypoints_test',
                            sources : unit_test_src + ['tests/unit/waypoints.cpp'],
                            kwargs  : unit_test_opts)

repeaters_test = executable('repeaters_test',
                            sources : unit_test_src + ['tests/unit/repeaters.cpp'],
                            kwargs  : unit_test_opts)

ook_presets_test = executable('ook_presets_test',
                              sources : unit_test_src + ['tests/unit/ook_presets.cpp'],
                              kwargs  : unit_test_opts)

sstv_image_test = executable('sstv_image_test',
                             sources : unit_test_src + ['tests/unit/sstv_image.cpp'],
                             kwargs  : unit_test_opts)

msg_contacts_test = executable('msg_contacts_test',
                               sources : unit_test_src + ['tests/unit/msg_contacts.cpp'],
                               kwargs  : unit_test_opts)

pocsag_rx_test = executable('pocsag_rx_test',
                            sources : unit_test_src + ['tests/unit/pocsag_rx.cpp'],
                            kwargs  : unit_test_opts)

codeplug_csv_test = executable('codeplug_csv_test',
                               sources : unit_test_src + ['tests/unit/codeplug_csv.cpp'],
                               kwargs  : unit_test_opts)

cps_edit_test = executable('cps_edit_test',
                           sources : unit_test_src + ['tests/unit/cps_edit.cpp'],
                           kwargs  : unit_test_opts)

channel_save_test = executable('channel_save_test',
                               sources : unit_test_src + ['tests/unit/channel_save.cpp'],
                               kwargs  : unit_test_opts)

channel_digits_test = executable('channel_digits_test',
                                 sources : unit_test_src + ['tests/unit/channel_digits.cpp'],
                                 kwargs  : unit_test_opts)

zone_place_test = executable('zone_place_test',
                             sources : unit_test_src + ['tests/unit/zone_place.cpp'],
                             kwargs  : unit_test_opts)

shortcut_test = executable('shortcut_test',
                           sources : unit_test_src + ['tests/unit/shortcut.cpp'],
                           kwargs  : unit_test_opts)

profile_test = executable('profile_test',
                          sources : unit_test_src + ['tests/unit/profile.cpp'],
                          kwargs  : unit_test_opts)

config_file_test = executable('config_file_test',
                              sources : unit_test_src + ['tests/unit/config_file.cpp'],
                              kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=configFile_load']})

settings_file_test = executable('settings_file_test',
                                sources : unit_test_src + ['tests/unit/settings_file.cpp'],
                                kwargs  : unit_test_opts)

sms_file_test = executable('sms_file_test',
                           sources : unit_test_src + ['tests/unit/sms_file.cpp'],
                           kwargs  : unit_test_opts)

voice_data_test = executable('voice_data_test',
                              sources : unit_test_src + ['tests/unit/voice_data.cpp'],
                              objects : unit_test_opts['objects'],
                              cpp_args : linux_cpp_args + ['-DVOICE_FILES_DIR="@0@"'.format(meson.project_source_root())],
                              include_directories : linux_inc,
                              c_args : linux_c_args,
                              dependencies : unit_test_opts['dependencies'],
                              link_args : unit_test_opts['link_args'])

voice_words_test = executable('voice_words_test',
                              sources : unit_test_src + ['tests/unit/voice_words.cpp'],
                              objects : unit_test_opts['objects'],
                              cpp_args : linux_cpp_args + ['-DVOICE_FILES_DIR="@0@"'.format(meson.project_source_root())],
                              include_directories : linux_inc,
                              c_args : linux_c_args,
                              dependencies : unit_test_opts['dependencies'],
                              link_args : unit_test_opts['link_args'])

m17_address_test = executable('m17_address_test',
                              sources : unit_test_src + ['tests/unit/m17_address.cpp'],
                              kwargs  : unit_test_opts)

userdb_test = executable('userdb_test',
                         sources : unit_test_src + ['tests/unit/userdb.cpp'],
                         kwargs  : unit_test_opts)

fs_test = executable('fs_test',
                     sources : unit_test_src + ['tests/unit/fs.cpp'],
                     kwargs  : unit_test_opts)

m17_dest_test = executable('m17_dest_test',
                           sources : unit_test_src + ['tests/unit/m17_dest.cpp'],
                           kwargs  : unit_test_opts)
sstv_save_test = executable('sstv_save_test',
                            sources : unit_test_src + ['tests/unit/sstv_save.cpp'],
                            kwargs  : unit_test_opts)
tools_test = executable('tools_test',
                        sources : unit_test_src + ['tests/unit/tools.cpp'],
                        kwargs  : unit_test_opts)
bmp_test = executable('bmp_test',
                      sources : unit_test_src + ['tests/unit/bmp.cpp'],
                      kwargs  : unit_test_opts)
text_edit_test = executable('text_edit_test',
                            sources : unit_test_src + ['tests/unit/text_edit.cpp'],
                            kwargs  : unit_test_opts)
fs_path_test = executable('fs_path_test',
                          sources : unit_test_src + ['tests/unit/fs_path.cpp'],
                          kwargs  : unit_test_opts)

file_browser_test = executable('file_browser_test',
                               sources : unit_test_src + ['tests/unit/file_browser.cpp'],
                               kwargs  : unit_test_opts)
rec_file_test = executable('rec_file_test',
                           sources : unit_test_src + ['tests/unit/rec_file.cpp',
                                                      'tests/unit/recorder_adpcm.cpp'],
                           kwargs  : unit_test_opts)

recorder_send_test = executable('recorder_send_test',
                                sources : unit_test_src + ['tests/unit/recorder_send.cpp'],
                                kwargs  : unit_test_opts)

audio_loop_owner_test = executable('audio_loop_owner_test',
  sources : unit_test_src + ['tests/unit/audio_loop_owner.cpp'],
  objects : unit_test_opts['objects'],
  c_args : linux_c_args,
  cpp_args : linux_cpp_args,
  include_directories : linux_inc,
  dependencies : [sdl_dep, threads_dep, codec2_dep, littlefs_dep, catch2_dep],
  link_args : linux_l_args)

recorder_speaker_test = executable('recorder_speaker_test',
  sources : unit_test_core_src + ['tests/unit/recorder_speaker.cpp'],
  c_args : linux_c_args + ['-DCONFIG_SPEAKER_RATE_MAX=8000'],
  cpp_args : linux_cpp_args + ['-DCONFIG_SPEAKER_RATE_MAX=8000'],
  include_directories : linux_inc,
  dependencies : [sdl_dep, threads_dep, codec2_dep, littlefs_dep, catch2_dep],
  link_args : linux_l_args)

ima_adpcm_test = executable('ima_adpcm_test',
                            sources : unit_test_src + ['tests/unit/ima_adpcm.cpp'],
                            kwargs  : unit_test_opts)

rec_queue_test = executable('rec_queue_test',
                            sources : unit_test_src + ['tests/unit/rec_queue.cpp'],
                            kwargs  : unit_test_opts)

rec_capture_test = executable('rec_capture_test',
                              sources : ['openrtx/src/core/rec_capture.c',
                                         'openrtx/src/core/rec_file.c',
                                         'tests/unit/rec_capture.cpp'],
                              c_args : linux_c_args,
                              cpp_args : linux_cpp_args,
                              include_directories : linux_inc,
                              dependencies : catch2_dep)

log_test = executable('log_test',
                      sources : unit_test_src + ['tests/unit/log.cpp'],
                      kwargs  : unit_test_opts)

bandplan_test = executable('bandplan_test',
                           sources : unit_test_src + ['tests/unit/bandplan.cpp'],
                           kwargs  : unit_test_opts)

gps_survey_test = executable('gps_survey_test',
                             sources : unit_test_src + ['tests/unit/gps_survey.cpp'],
                             kwargs  : unit_test_opts)

gps_trip_test = executable('gps_trip_test',
                           sources : unit_test_src + ['tests/unit/gps_trip.cpp'],
                           kwargs  : unit_test_opts)

gpx_test = executable('gpx_test',
                      sources : unit_test_src + ['tests/unit/gpx.cpp'],
                      kwargs  : unit_test_opts)

script_test = executable('script_test',
                        sources : unit_test_src + ['tests/unit/script.cpp'],
                        kwargs  : unit_test_opts)

demo_scripts_test = executable('demo_scripts_test',
                               sources : unit_test_src + ['tests/unit/demo_scripts.cpp'],
                               kwargs  : unit_test_opts + {'cpp_args' : linux_cpp_args +
                                ['-DDEMO_DIR="' + meson.project_source_root() + '/scripts/demo/volume"']})

script_guard_test = executable('script_guard_test',
                              sources : unit_test_src + ['tests/unit/script_guard.cpp'],
                              kwargs  : unit_test_opts)

script_cmd_test = executable('script_cmd_test',
                            sources : unit_test_src + ['tests/unit/script_cmd.cpp'],
                            kwargs  : unit_test_opts)

eventlog_test = executable('eventlog_test',
                           sources : unit_test_src + ['tests/unit/eventlog.cpp'],
                           kwargs  : unit_test_opts)

overlog_test = executable('overlog_test',
                          sources : unit_test_src + ['tests/unit/overlog.cpp'],
                          kwargs  : unit_test_opts)

cps_fs_test = executable('cps_fs_test',
                         sources : unit_test_src + ['tests/unit/cps_fs.cpp'],
                         kwargs  : unit_test_opts)

usb_sync_test = executable('usb_sync_test',
                           sources : unit_test_src + ['tests/unit/usb_sync.cpp'],
                           kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=rtx_isTransmitting']})

settings_save_test = executable('settings_save_test',
                                sources : unit_test_src + ['tests/unit/settings_save.cpp'],
                                kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=rtx_isTransmitting,--wrap=fs_write,--wrap=getTick,--wrap=getCurrentFreeHeap']})

hostlink_config_test = executable('hostlink_config_test',
                                  sources : unit_test_src + ['tests/unit/hostlink_config.cpp'],
                                  kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=rtx_isTransmitting']})

hostlink_cps_test = executable('hostlink_cps_test',
                               sources : unit_test_src + ['tests/unit/hostlink_cps.cpp'],
                               kwargs  : unit_test_opts)

ncm_test = executable('ncm_test',
                      sources : ['openrtx/src/core/ncm.c', 'tests/unit/ncm.cpp'],
                      kwargs  : own_test_opts)

netcard_test = executable('netcard_test',
                          sources : ['openrtx/src/core/inet.c',
                                     'openrtx/src/core/netcard.c',
                                     'openrtx/src/core/net_address.c',
                                     'tests/unit/net_address.cpp',
                                     'tests/unit/netcard.cpp'],
                          kwargs  : own_test_opts)

selcall_decoder_test = executable('selcall_decoder_test',
                                  sources : ['openrtx/src/core/selcall.c',
                                             'openrtx/src/core/SelcallDecoder.cpp',
                                             'tests/unit/SelcallDecoder.cpp'],
                                  kwargs  : own_test_opts)

dtmf_rx_test = executable('dtmf_rx_test',
                          sources : ['openrtx/src/protocols/data/dtmf.c',
                                     'openrtx/src/core/DtmfDecoder.cpp',
                                     'openrtx/src/core/code_squelch.c',
                                     'tests/unit/dtmf_rx.cpp'],
                          kwargs  : own_test_opts)

msk_id_test = executable('msk_id_test',
                         sources : ['openrtx/src/core/crc.c',
                                    'openrtx/src/protocols/data/MskDemodulator.cpp',
                                    'openrtx/src/protocols/data/MskFrameSync.cpp',
                                    'openrtx/src/protocols/data/MskIdDecoder.cpp',
                                    'openrtx/src/protocols/data/MskModulator.cpp',
                                    'openrtx/src/core/mdc_tx.cpp',
                                    'openrtx/src/protocols/data/mdc1200.c',
                                    'openrtx/src/protocols/data/fleetsync.c',
                                    'tests/unit/msk_id.cpp'],
                         kwargs  : own_test_opts)

overlog_selcall_test = executable('overlog_selcall_test',
  sources : ['openrtx/src/rtx/overlog.c', 'tests/unit/overlog_selcall.cpp'],
  c_args : linux_c_args + ['-DCONFIG_SELCALL'],
  cpp_args : linux_cpp_args + ['-DCONFIG_SELCALL'],
  link_args : linux_l_args,
  include_directories : linux_inc,
  dependencies : catch2_dep)

usb_sound_no_memory_test = executable('usb_sound_no_memory_test',
  sources : unit_test_src + ['tests/unit/usb_sound_no_memory.cpp'],
  kwargs  : unit_test_opts)

fm_rxid_test = executable('fm_rxid_test',
                          sources : ['openrtx/src/core/selcall.c',
                                     'openrtx/src/core/SelcallDecoder.cpp',
                                     'openrtx/src/core/audio_spectrum.c',
                                     'openrtx/src/core/fm_rxid.cpp',
                                     'openrtx/src/core/DtmfDecoder.cpp',
                                     'openrtx/src/core/crc.c',
                                     'openrtx/src/protocols/data/MskDemodulator.cpp',
                                     'openrtx/src/protocols/data/MskFrameSync.cpp',
                                     'openrtx/src/protocols/data/MskIdDecoder.cpp',
                                     'openrtx/src/protocols/data/mdc1200.c',
                                     'openrtx/src/protocols/data/fleetsync.c',
                                     'openrtx/src/protocols/data/same.c',
                                     'openrtx/src/protocols/data/SameDecoder.cpp',
                                     'openrtx/src/protocols/data/ToneSlicer.cpp',
                                     'openrtx/src/protocols/data/dsc.c',
                                     'openrtx/src/protocols/data/DscDecoder.cpp',
                                     'tests/unit/fm_rxid.cpp'],
                          kwargs  : own_test_opts)

dmr_udp_test = executable('dmr_udp_test',
                          sources : ['openrtx/src/core/inet.c',
                                     'openrtx/src/protocols/data/dmr_udp.c',
                                     'tests/unit/dmr_udp.cpp'],
                          kwargs  : own_test_opts)

net_pack_test = executable('net_pack_test',
                           sources : ['openrtx/src/core/inet.c',
                                      'openrtx/src/core/pack.c',
                                      'openrtx/src/protocols/data/dmr_udp.c',
                                      'openrtx/src/protocols/data/net_pack.c',
                                      'tests/unit/net_pack.cpp'],
                           kwargs  : own_test_opts)

netbridge_test = executable('netbridge_test',
                            sources : ['openrtx/src/core/inet.c',
                                       'openrtx/src/core/netcard.c',
                                       'openrtx/src/core/net_address.c',
                                       'openrtx/src/core/netbridge.c',
                                       'openrtx/src/core/net_hostlink.c',
                                       'openrtx/src/core/net_auth.c',
                                       'openrtx/src/core/sha256.c',
                                       'tests/unit/netbridge.cpp'],
                            kwargs  : own_test_opts)

aes256_test = executable('aes256_test',
                         sources : ['openrtx/src/core/aes256.c',
                                    'openrtx/src/core/sha256.c',
                                    'tests/unit/aes256.cpp'],
                         kwargs  : own_test_opts)

msg_crypt_test = executable('msg_crypt_test',
                            sources : ['openrtx/src/core/aes256.c',
                                       'openrtx/src/core/base64.c',
                                       'openrtx/src/core/csv.c',
                                       'openrtx/src/core/msg_contacts.c',
                                       'openrtx/src/core/msg_crypt.c',
                                       'openrtx/src/core/sha256.c',
                                       'openrtx/src/core/text_file.c',
                                       'openrtx/src/protocols/data/sms_history.c',
                                       'tests/unit/msg_crypt.cpp'],
                            kwargs  : own_test_opts)

sha256_test = executable('sha256_test',
                         sources : ['openrtx/src/core/sha256.c',
                                    'tests/unit/sha256.cpp'],
                         kwargs  : own_test_opts)

tcp_test = executable('tcp_test',
                      sources : ['openrtx/src/core/inet.c',
                                 'openrtx/src/core/tcp.c',
                                 'tests/unit/tcp.cpp'],
                      kwargs  : own_test_opts)

# The radio of tests/unit/air_channel.hpp in the place of the real one
air_link_args = ['-Wl,--wrap=rtx_isTransmitting',
                 '-Wl,--wrap=rtx_getTxFrequency',
                 '-Wl,--wrap=rtx_channelQuiet',
                 '-Wl,--wrap=rtx_stopTx',
                 '-Wl,--wrap=platform_getPttStatus']

dns_test = executable('dns_test',
                      sources : ['openrtx/src/core/dns.c',
                                 'tests/unit/dns.cpp'],
                      kwargs  : own_test_opts)

net_socket_test = executable('net_socket_test',
                             sources : unit_test_src + ['tests/unit/net_socket.cpp'],
                             kwargs  : unit_test_opts + {'link_args' : linux_l_args + air_link_args})

url_test = executable('url_test',
                      sources : ['openrtx/src/core/url.c',
                                 'tests/unit/url.cpp'],
                      kwargs  : own_test_opts)

http_client_test = executable('http_client_test',
                              sources : ['openrtx/src/core/http.c',
                                         'openrtx/src/core/http_client.c',
                                         'openrtx/src/core/net_auth.c',
                                         'openrtx/src/core/sha256.c',
                                         'openrtx/src/core/url.c',
                                         'tests/unit/http_client.cpp'],
                              kwargs  : own_test_opts)

html_text_test = executable('html_text_test',
                            sources : ['openrtx/src/core/html_text.c',
                                       'openrtx/src/core/http.c',
                                       'openrtx/src/core/net_auth.c',
                                       'openrtx/src/core/sha256.c',
                                       'tests/unit/html_text.cpp'],
                            kwargs  : own_test_opts)

browser_test = executable('browser_test',
                          sources : unit_test_src + ['tests/unit/browser.cpp'],
                          kwargs  : unit_test_opts + {'link_args' : linux_l_args + air_link_args})

net_console_test = executable('net_console_test',
                              sources : ['openrtx/src/core/irc.c',
                                         'openrtx/src/core/net_console.c',
                                         'tests/unit/net_console.cpp',
                                         'tests/unit/irc.cpp'],
                              kwargs  : own_test_opts)

net_term_test = executable('net_term_test',
                           sources : unit_test_src + ['tests/unit/net_term.cpp'],
                           kwargs  : unit_test_opts + {'link_args' : linux_l_args + air_link_args})

net_talk_test = executable('net_talk_test',
                           sources : unit_test_src + ['tests/unit/net_talk.cpp'],
                           kwargs  : unit_test_opts)

net_board_test = executable('net_board_test',
                            sources : unit_test_src + ['tests/unit/net_board.cpp'],
                            kwargs  : unit_test_opts)

net_auth_test = executable('net_auth_test',
                           sources : ['openrtx/src/core/sha256.c',
                                      'openrtx/src/core/net_auth.c',
                                      'tests/unit/net_auth.cpp'],
                           kwargs  : own_test_opts)

net_guard_test = executable('net_guard_test',
                            sources : unit_test_src + ['tests/unit/net_guard.cpp'],
                            kwargs  : unit_test_opts)

net_services_test = executable('net_services_test',
                               sources : unit_test_src + ['tests/unit/net_services.cpp'],
                               kwargs  : unit_test_opts)

http_test = executable('http_test',
                       sources : ['openrtx/src/core/sha256.c',
                                  'openrtx/src/core/net_auth.c',
                                  'openrtx/src/core/http.c',
                                  'tests/unit/http.cpp'],
                       kwargs  : own_test_opts)

http_server_test = executable('http_server_test',
                              sources : unit_test_src + ['tests/unit/http_server.cpp'],
                              kwargs  : unit_test_opts + {'cpp_args' : linux_cpp_args +
                                ['-DEXAMPLES_DIR="' + meson.project_source_root() + '/scripts/examples/www"']})

mtp_test = executable('mtp_test',
                      sources : unit_test_src + ['tests/unit/mtp.cpp'],
                      kwargs  : unit_test_opts)

hostlink_fs_test = executable('hostlink_fs_test',
                              sources : unit_test_src + ['tests/unit/hostlink_fs.cpp'],
                              kwargs  : unit_test_opts + {
                                'link_args' : unit_test_opts['link_args'] + [
                                  '-Wl,--wrap=nvm_read', '-Wl,--wrap=nvm_write',
                                  '-Wl,--wrap=nvm_erase']})

hostlink_frame_test = executable('hostlink_frame_test',
                                 sources : unit_test_src + ['tests/unit/hostlink_frame.cpp'],
                                 kwargs  : unit_test_opts)

chess_test = executable('chess_test',
                        sources : unit_test_src + ['tests/unit/chess.cpp'],
                        kwargs  : unit_test_opts)

games_test = executable('games_test',
                        sources : unit_test_src + ['tests/unit/games.cpp'],
                        kwargs  : unit_test_opts)

channel_dir_test = executable('channel_dir_test',
                              sources : unit_test_src + ['tests/unit/channel_dir.cpp'],
                              kwargs  : unit_test_opts)

dmr_call_test = executable('dmr_call_test',
                           sources : unit_test_src + ['tests/unit/dmr_call.cpp'],
                           kwargs  : unit_test_opts)

net_air_test = executable('net_air_test',
                          sources : unit_test_src + ['tests/unit/net_air.cpp'],
                          kwargs  : unit_test_opts + {'link_args' : linux_l_args + air_link_args
                                                      + ['-Wl,--wrap=cps_readContact',
                                                         '-Wl,--wrap=pthread_mutex_lock']})

net_address_share_test = executable('net_address_share_test',
                                    sources : unit_test_src + ['tests/unit/net_address_share.cpp'],
                                    kwargs  : unit_test_opts + {'link_args' : linux_l_args + air_link_args})

remote_status_test = executable('remote_status_test',
                                sources : unit_test_src + ['tests/unit/remote_status.cpp'],
                                kwargs  : unit_test_opts + {'link_args' : linux_l_args + air_link_args})

dmr_net_test = executable('dmr_net_test',
                          sources : unit_test_src + ['tests/unit/dmr_net.cpp'],
                          kwargs  : unit_test_opts)

game_link_test = executable('game_link_test',
                            sources : unit_test_src + ['tests/unit/game_link.cpp'],
                            kwargs  : unit_test_opts)

ui_games_test = executable('ui_games_test',
                           sources : unit_test_src + ['tests/unit/ui_games.cpp'],
                           kwargs  : unit_test_opts)

theme_test = executable('theme_test',
                        sources : unit_test_src + ['tests/unit/theme.cpp'],
                        kwargs  : unit_test_opts)

settings_table_test = executable('settings_table_test',
                                 sources : unit_test_src + ['tests/unit/settings_table.cpp'],
                                 kwargs  : unit_test_opts)

help_test = executable('help_test',
                       sources : unit_test_src + ['tests/unit/help.cpp',
                                                  'tests/unit/help_source.c',
                                                  'tests/unit/help_source_plus.c'],
                       kwargs  : unit_test_opts)

hostlink_kiss_test = executable('hostlink_kiss_test',
                                sources : unit_test_src + ['tests/unit/hostlink_kiss.cpp'],
                                kwargs  : unit_test_opts)

hostlink_scope_test = executable('hostlink_scope_test',
                                 sources : unit_test_src + ['tests/unit/hostlink_scope.cpp'],
                                 kwargs  : unit_test_opts)

ysf_frame_test = executable('ysf_frame_test',
                            sources : unit_test_src + ['tests/unit/ysf_frame.cpp'],
                            kwargs  : unit_test_opts)

dstar_test = executable('dstar_test',
                        sources : unit_test_src + ['tests/unit/dstar.cpp'],
                        kwargs  : unit_test_opts)

p25_test = executable('p25_test',
                      sources : unit_test_src + ['tests/unit/p25.cpp'],
                      kwargs  : unit_test_opts)

rx_all_test = executable('rx_all_test',
                         sources : unit_test_src + ['tests/unit/rx_all.cpp'],
                         kwargs  : unit_test_opts)

all_modes_test = executable('all_modes_test',
                            sources : unit_test_src + ['tests/unit/all_modes.cpp'],
                            kwargs  : unit_test_opts + {'link_args' : linux_l_args + ['-Wl,--wrap=getTick',
                                                                                      '-Wl,--wrap=platform_getPttStatus']})

mode_detector_test = executable('mode_detector_test',
                                sources : unit_test_src + ['tests/platform/M17Signal.cpp',
                                                           'tests/unit/mode_detector.cpp'],
                                kwargs  : unit_test_opts + {'include_directories' : m17_signal_inc})

nxdn_test = executable('nxdn_test',
                       sources : unit_test_src + ['tests/unit/nxdn.cpp'],
                       kwargs  : unit_test_opts)

ysf_modem_test = executable('ysf_modem_test',
                            sources : unit_test_src + fm_copy_src + ['tests/unit/ysf_modem.cpp'],
                            kwargs  : unit_test_opts + {'include_directories' : m17_signal_inc})

dmr_sms_test = executable('dmr_sms_test',
                          sources : unit_test_src + ['openrtx/src/protocols/data/dmr_data.c',
                                                     'openrtx/src/protocols/data/dmr_sms.c',
                                                     'tests/unit/dmr_sms.cpp'],
                          kwargs  : unit_test_opts)

dmr_confirmed_test = executable('dmr_confirmed_test',
                                sources : unit_test_src + ['openrtx/src/protocols/data/dmr_data.c',
                                                           'openrtx/src/protocols/data/dmr_arq.c',
                                                           'tests/unit/dmr_confirmed.cpp'],
                                kwargs  : unit_test_opts)

dmr_opmode_test = executable('dmr_opmode_test',
                             sources : ['openrtx/src/rtx/OpMode_DMR.cpp',
                                        'openrtx/src/protocols/data/dmr_data.c',
                                        'openrtx/src/protocols/data/dmr_arq.c',
                                        'openrtx/src/protocols/data/dmr_sms.c',
                                        'openrtx/src/protocols/data/dmr_udp.c',
                                        'openrtx/src/protocols/data/dmr_lrrp.c',
                                        'openrtx/src/protocols/data/dmr_alias.c',
                                        'openrtx/src/protocols/data/dmr_gps_info.c',
                                        'openrtx/src/core/gps.c',
                                        'openrtx/src/core/position.c',
                                        'openrtx/src/protocols/data/dmr_signal.c',
                                        'openrtx/src/core/dmr_call.c',
                                        'openrtx/src/core/msg_delivery.c',
                                        'openrtx/src/core/rssi.c',
                                        'openrtx/src/core/inet.c',
                                       'openrtx/src/core/data_heard.c',
                                  'openrtx/src/core/crc.c',
                                        'tests/unit/dmr_opmode.cpp'],
                             c_args : linux_c_args + ['-DCONFIG_DMR'],
                             cpp_args : linux_cpp_args + ['-DCONFIG_DMR'],
                             include_directories : linux_inc,
                             link_args : linux_l_args,
                             dependencies : catch2_dep)

erasure_test = executable('erasure_test',
                          sources : unit_test_src + ['tests/unit/erasure.cpp'],
                          kwargs  : unit_test_opts)

fileshare_test = executable('fileshare_test',
                            sources : unit_test_src
                                      + ['tests/unit/fileshare.cpp'],
                            kwargs  : unit_test_opts)

lzpack_test = executable('lzpack_test',
                         sources : unit_test_src + ['tests/unit/lzpack.cpp'],
                         kwargs  : unit_test_opts)

filexfer_test = executable('filexfer_test',
                           sources : unit_test_src + ['tests/unit/filexfer.cpp'],
                           kwargs  : unit_test_opts)

xfer_test = executable('xfer_test',
                       sources : unit_test_src + ['tests/unit/xfer.cpp'],
                       kwargs  : unit_test_opts)

zone_share_test = executable('zone_share_test',
                             sources : unit_test_src + ['tests/unit/zone_share.cpp'],
                             kwargs  : unit_test_opts)

dmr_lrrp_test = executable('dmr_lrrp_test',
                           sources : unit_test_src + ['openrtx/src/protocols/data/dmr_data.c',
                                                      'openrtx/src/protocols/data/dmr_lrrp.c',
                                                      'tests/unit/dmr_lrrp.cpp'],
                           kwargs  : unit_test_opts)

dmr_gps_info_test = executable('dmr_gps_info_test',
                               sources : unit_test_src + ['openrtx/src/protocols/data/dmr_gps_info.c',
                                                          'tests/unit/dmr_gps_info.cpp'],
                               kwargs  : unit_test_opts)

dmr_alias_test = executable('dmr_alias_test',
                            sources : unit_test_src + ['openrtx/src/protocols/data/dmr_alias.c',
                                                       'tests/unit/dmr_alias.cpp'],
                            kwargs  : unit_test_opts)

dmr_colorcode_test = executable('dmr_colorcode_test',
                                sources : unit_test_src + ['openrtx/src/protocols/data/dmr_colorcode.c',
                                                           'tests/unit/dmr_colorcode.cpp'],
                                kwargs  : unit_test_opts)

dmr_signal_test = executable('dmr_signal_test',
                             sources : unit_test_src + ['openrtx/src/protocols/data/dmr_signal.c',
                                                        'tests/unit/dmr_signal.cpp'],
                             kwargs  : unit_test_opts)

rx_watch_test = executable('rx_watch_test',
                           sources : unit_test_src + ['tests/unit/rx_watch.cpp'],
                           kwargs  : unit_test_opts)

standby_test = executable('standby_test',
                          sources : unit_test_src + ['tests/unit/standby.cpp'],
                          kwargs  : unit_test_opts)

low_shelf_test = executable('low_shelf_test',
                            sources : unit_test_src + ['tests/unit/low_shelf.cpp'],
                            kwargs  : unit_test_opts)

codec2_dmr_test = executable('codec2_dmr_test',
                             sources : unit_test_src + ['openrtx/src/core/codec2_dmr.c',
                                                        'tests/unit/codec2_dmr.cpp'],
                             kwargs  : unit_test_opts)

dcs_test = executable('dcs_test',
                     sources : unit_test_src + ['tests/unit/dcs.cpp'],
                     kwargs  : unit_test_opts)

tx_timer_test = executable('tx_timer_test',
                           sources : unit_test_src + ['tests/unit/tx_timer.cpp'],
                           kwargs  : unit_test_opts)

tone_search_test = executable('tone_search_test',
                              sources : unit_test_src
                                        + ['tests/unit/tone_search.cpp'],
                              kwargs  : unit_test_opts)

rssi_test = executable('rssi_test',
                      sources : unit_test_src + ['tests/unit/rssi.cpp'],
                      kwargs  : unit_test_opts)

fm_tail_test = executable('fm_tail_test',
                         sources : ['openrtx/src/rtx/OpMode_FM.cpp',
                                    'openrtx/src/core/tx_timer.c',
                                    'openrtx/src/protocols/data/dsc.c',
                                    'openrtx/src/core/roger_beep.c',
                                    'openrtx/src/core/code_squelch.c',
                                    'openrtx/src/core/selcall.c',
                                    'openrtx/src/core/mic_vox.c',
                                    'openrtx/src/core/dtmf_keys.c',
                                    'openrtx/src/protocols/data/dtmf.c',
                                    'tests/unit/fm_tail.cpp'],
                         c_args : linux_c_args + ['-DCONFIG_TONE_TAIL',
                                                  '-DCONFIG_FM_ADMIT',
                                                  '-DCONFIG_DTMF_KEYS',
                                                  '-DCONFIG_ROGER_BEEP',
                                                  '-DCONFIG_SELCALL',
                                                  '-DCONFIG_FM_TX_MCU',
                                                  '-DCONFIG_USB_SOUND'],
                         cpp_args : linux_cpp_args + ['-DCONFIG_TONE_TAIL',
                                                      '-DCONFIG_FM_ADMIT',
                                                      '-DCONFIG_ROGER_BEEP',
                                                      '-DCONFIG_SELCALL',
                                                  '-DCONFIG_FM_TX_MCU',
                                                      '-DCONFIG_USB_SOUND'],
                         link_args : linux_l_args,
                         include_directories : linux_inc,
                         dependencies : catch2_dep)

scope_test = executable('scope_test',
                       sources : unit_test_src + ['tests/unit/scope.cpp'],
                       kwargs  : unit_test_opts)

gps_distance_test = executable('gps_distance_test',
                              sources : unit_test_src + ['tests/unit/gps_distance.cpp'],
                              kwargs  : unit_test_opts)

gps_grid_test = executable('gps_grid_test',
                          sources : unit_test_src + ['tests/unit/gps_grid.cpp'],
                          kwargs  : unit_test_opts)

foxhunt_test = executable('foxhunt_test',
                         sources : unit_test_src + ['tests/unit/foxhunt.cpp'],
                         kwargs  : unit_test_opts)

scan_test = executable('scan_test',
                      sources : unit_test_src + ['tests/unit/scan.cpp'],
                      kwargs  : unit_test_opts)

dualwatch_test = executable('dualwatch_test',
                      sources : unit_test_src + ['tests/unit/dualwatch.cpp'],
                      kwargs  : unit_test_opts)

mesh_test = executable('mesh_test',
                       sources : unit_test_src + ['tests/unit/mesh.cpp'],
                       kwargs  : unit_test_opts)

tx_power_test = executable('tx_power_test',
                           sources : unit_test_src + ['tests/unit/tx_power.cpp'],
                           kwargs  : unit_test_opts)

ook_rx_test = executable('ook_rx_test',
                         sources : unit_test_src + ['tests/unit/ook_rx.cpp'],
                         kwargs : unit_test_opts)

ook_list_test = executable('ook_list_test',
                           sources : unit_test_src + ['tests/unit/ook_list.cpp'],
                           kwargs : unit_test_opts)

rtty_test = executable('rtty_test',
                       sources : unit_test_src + ['tests/unit/rtty.cpp'],
                       kwargs  : unit_test_opts)

rtty_sms_test = executable('rtty_sms_test',
                            sources : unit_test_src + ['tests/unit/rtty_sms.cpp'],
                            kwargs  : unit_test_opts)

c6000_slots_test = executable('c6000_slots_test',
                              sources : unit_test_src + ['platform/drivers/audio/C6000_slots.cpp',
                                                         'tests/unit/C6000_slots.cpp'],
                              kwargs  : unit_test_opts)

c6000_halves_test = executable('c6000_halves_test',
                               sources : unit_test_src + ['platform/drivers/audio/C6000_halves.cpp',
                                                          'tests/unit/C6000_halves.cpp'],
                               kwargs  : unit_test_opts)

c6000_audio_test = executable('c6000_audio_test',
  sources : ['platform/drivers/audio/C6000_symtx.cpp',
             'platform/drivers/audio/C6000_slots.cpp',
             'platform/drivers/audio/C6000_fmrx.cpp',
             'platform/drivers/audio/C6000_halves.cpp',
             'tests/unit/C6000_audio.cpp'],
  cpp_args : linux_cpp_args,
  link_args : linux_l_args,
  include_directories : ['tests/unit/c6000_mock', 'openrtx/include', 'platform'],
  dependencies : [threads_dep, catch2_dep])

c6000_i2s_audio_test = executable('c6000_i2s_audio_test',
  sources : ['platform/drivers/audio/C6000_symtx.cpp',
             'platform/drivers/audio/C6000_slots.cpp',
             'platform/drivers/audio/C6000_fmrx.cpp',
             'platform/drivers/audio/C6000_halves.cpp',
             'tests/unit/C6000_audio.cpp'],
  cpp_args : linux_cpp_args + ['-DCONFIG_RX_TAP_I2S'],
  link_args : linux_l_args,
  include_directories : ['tests/unit/c6000_mock', 'openrtx/include', 'platform'],
  dependencies : [threads_dep, catch2_dep])

# Baseband replay (tests/platform/M17Replay.hpp): a command line tool and a
# unit test replaying a committed recording through the same class. The test
# gets the asset directory as an absolute path so it does not depend on the
# directory it is run from.
m17_replay_src = ['tests/platform/M17Replay.cpp']
m17_replay_inc = linux_inc + ['tests/platform']
m17_replay_tool = executable('m17_replay_tool',
                             sources             : unit_test_src + m17_replay_src + ['tests/platform/m17_replay_tool.cpp'],
                             objects             : unit_test_opts['objects'],
                             c_args              : linux_c_args,
                             cpp_args            : linux_cpp_args,
                             include_directories : m17_replay_inc,
                             dependencies        : [sdl_dep, threads_dep, codec2_dep, littlefs_dep],
                             link_args           : linux_l_args)

m17_signal_tool = executable('m17_signal_tool',
                             sources             : unit_test_src + m17_signal_src + ['tests/platform/m17_signal_tool.cpp'],
                             objects             : unit_test_opts['objects'],
                             c_args              : linux_c_args,
                             cpp_args            : linux_cpp_args,
                             include_directories : m17_replay_inc,
                             dependencies        : [sdl_dep, threads_dep, codec2_dep, littlefs_dep],
                             link_args           : linux_l_args)

ook_replay_tool = executable('ook_replay_tool',
                             sources             : unit_test_src + ['tests/platform/ook_replay_tool.cpp'],
                             objects             : unit_test_opts['objects'],
                             c_args              : linux_c_args,
                             cpp_args            : linux_cpp_args,
                             include_directories : linux_inc,
                             dependencies        : [sdl_dep, threads_dep, codec2_dep, littlefs_dep],
                             link_args           : linux_l_args)

net_tap_tool = executable('net_tap_tool',
                          sources             : unit_test_src + ['tests/platform/net_tap_tool.cpp'],
                          objects             : unit_test_opts['objects'],
                          c_args              : linux_c_args,
                          cpp_args            : linux_cpp_args,
                          include_directories : linux_inc,
                          dependencies        : [sdl_dep, threads_dep, codec2_dep, littlefs_dep],
                          link_args           : linux_l_args + air_link_args)

# Its modulator sends to an audio stream, as on the radios
m17_air_core = []
foreach src : unit_test_core_src
  if src != 'openrtx/src/protocols/M17/Modulator.cpp'
    m17_air_core += src
  endif
endforeach
m17_net_tool = executable('m17_net_tool',
                          sources             : ['openrtx/src/protocols/M17/Modulator.cpp',
                                                 'tests/platform/AirLink.cpp',
                                                 'tests/platform/m17_net_tool.cpp'],
                          objects             : unit_test_core.extract_objects(m17_air_core),
                          c_args              : linux_c_args,
                          cpp_args            : linux_cpp_args + ['-DCONFIG_M17_TX_STREAM'],
                          include_directories : m17_replay_inc,
                          dependencies        : [sdl_dep, threads_dep, codec2_dep, littlefs_dep],
                          link_args           : linux_l_args + ['-Wl,--wrap=file_source_audio_driver',
                                                                '-Wl,--wrap=file_sink_audio_driver'])

m17_replay_test_opts = unit_test_opts + {'include_directories' : m17_replay_inc,
                                         'cpp_args' : linux_cpp_args +
      ['-DREPLAY_ASSET_DIR="' + meson.project_source_root() / 'tests/unit/assets' + '"']}
m17_replay_test = executable('m17_replay_test',
                             sources : unit_test_src + m17_replay_src + m17_signal_src + ['tests/unit/M17_replay.cpp'],
                             kwargs  : m17_replay_test_opts)

# Own sources, not unit_test_src: the test defines the NVM table, over a RAM
# flash, in place of the emulator's
settings_storage_test = executable('settings_storage_test',
                                   sources : ['openrtx/src/core/crc.c',
                                              'openrtx/src/core/nvmem_access.c',
                                              'platform/drivers/NVM/eeep.c',
                                              'platform/drivers/NVM/block_flags.c',
                                              'tests/unit/settings_storage.cpp'],
                                   kwargs  : own_test_opts)

test('M17 Golay Unit Test',   m17_golay_test)
test('M17 Viterbi Unit Test', m17_viterbi_test)
test('M17 Demodulator Test',  m17_demodulator_test)
test('M17 RRC Test',          m17_rrc_test)
test('M17 Callsign Unit Test',          m17_callsign_test)
test('M17 Meta Text Unit Test',         m17_metatext_test)
test('Codeplug Test',         cps_test)
## test('Linux InputStream Test', linux_inputStream_test)
test('minmea conversion Test', minmea_conversion_test)
test('OOK waveform Test', ook_test)
test('OOK receive Test', ook_rx_test)
test('OOK heard list Test', ook_list_test)
test('AX.25 frame Test', ax25_test)
test('APRS position Test', aprs_test)
test('APRS station list Test', aprs_stations_test)
test('APRS digipeater Test', aprs_digi_test)
test('DMR Voice Golay Test', ambe_golay_test)
test('AMBE voice', ambe_voice_test)
test('Reed-Solomon Test', reed_solomon_test)
test('FX.25 and IL2P Test', aprs_fec_test)
test('Packet at 4800 baud', il2p_receiver_test)
test('Radiosonde RS41 Test', rs41_test)
test('Marine DSC and ATIS Test', dsc_test)
test('406 MHz Beacon Test', beacon406_test, timeout : 120) # ~27 s
test('Radiosonde DFM Test', dfm_test)
test('FLEX Pager Test', flex_test)
test('Radiosonde list Test', sonde_rx_test)
test('Weather alerts Test', same_test)
test('APRS automatic frames Test', aprs_auto_test)
test('APRS Beacon Times and Text Test', aprs_beacon_test)
test('APRS Away From the Channel Test', aprs_away_test)
test('DMR voice level',      voice_level_test)
test('Microphone compressor', mic_comp_test)
test('Callsign to DMR ID', callsign_id_test)
test('UI Menu Help', ui_menu_help_test)
test('Crash Event', crash_event_test)
test('Data heard', data_heard_test)
test('Lone worker timer', lone_worker_test)
test('Automatic TX limit', auto_tx_test)
test('Tone tail',            tone_tail_test)
test('DMR roaming',          dmr_roam_test)
test('Message delivery',     msg_delivery_test)
test('AX.25 AFSK modulator Test', ax25_modulator_test)
test('CW keyer Test', cw_test)
test('Hellschreiber and DTMF Test', hell_dtmf_test)
test('SSTV Martin M1 Test', sstv_test)
test('SSTV RX Test', sstv_rx_test, timeout : 300)
test('Memory profiling Test', memprof_test)
test('SMS history Test', sms_history_test)
test('OpMode heap Test', opmode_heap_test)
test('APRS mode', aprs_opmode_test)
test('APRS beacons from other modes', beacon_channel_test)
test('TX everywhere', tx_everywhere_test)
test('TX power levels Test', tx_power_test)
test('DCS Test', dcs_test)
test('TX Timer and PTT Toggle Test', tx_timer_test)
test('CTCSS and DCS Tone Search Test', tone_search_test)
test('RSSI and Squelch Test', rssi_test)
test('FM Tone Tail Test', fm_tail_test)
test('Band Scope Test', scope_test)
test('GPS Distance Test', gps_distance_test)
test('GPS Grid Test', gps_grid_test)
test('Fox Hunt Test', foxhunt_test)
test('Scan Engine Test', scan_test)
test('Dual Watch Test', dualwatch_test)
test('Mesh messaging Test', mesh_test)
test('POCSAG codec Test', pocsag_test)
test('RTTY encoder Test', rtty_test)
test('RTTY SMS framing Test', rtty_sms_test)
test('UI Check Standby Test', ui_check_standby_test)
test('M17 Packet Frame Test', m17_packet_test)
test('M17 SMS Test', m17_sms_test)
test('Message Request Test', rtx_request_test)
test('Own Channel Test', own_channel_test)
test('M17 Refused Text Test', m17_refused_test)
test('M17 Net Test',          m17_net_test)
test('M17 BERT Test', m17_bert_test)
test('DSP Oversampling Test', dsp_oversampling_test)
test('DSP DC Block Test',    dsp_dcblock_test)
test('GFX Text Test',        gfx_text_test)
test('Audio Codec Test',     audio_codec_test)
test('DMR2 Codec2 Vocoder Test', codec2_dmr_test)
test('Low shelf filter',     low_shelf_test)
test('Standby',              standby_test)
test('Low power watch',      rx_watch_test)
test('DMR SMS Test',         dmr_sms_test)
test('DMR confirmed data',   dmr_confirmed_test)
test('DMR mode data',        dmr_opmode_test)
test('DMR call targets',     dmr_call_test)
test('Channel direction',    channel_dir_test)
test('YSF Frame Test',       ysf_frame_test)
test('YSF Modem Test',       ysf_modem_test)
test('P25 Test',             p25_test)
test('NXDN Test',            nxdn_test)
test('Mode Detector Test',   mode_detector_test)
test('Receive All Test',     rx_all_test)
test('All Modes Test',       all_modes_test)
test('D-STAR Test',          dstar_test)
test('DMR LRRP Test',        dmr_lrrp_test)
test('DMR Alias Test',       dmr_alias_test)
test('DMR position in voice', dmr_gps_info_test)
test('DMR Colour Code Test', dmr_colorcode_test)
test('DMR Signal Test',      dmr_signal_test)
test('Host Link Frame Test', hostlink_frame_test)
test('Host Link NVM Test', hostlink_nvm_test)
test('W25Qx Security Register Test', w25qx_security_test)
test('M17 Decoder Test', m17_decoder_test)
test('HR_C6000 Symbol Slots Test', c6000_slots_test)
test('HR_C6000 FM Copy Halves Test', c6000_halves_test)
test('Recorder 8 kHz Speaker Test', recorder_speaker_test)
test('Recorder Send Test', recorder_send_test)
test('Audio Loop Owner Test', audio_loop_owner_test)
test('HR_C6000 Audio Drivers Test', c6000_audio_test)
test('HR_C6000 I2S Audio Drivers Test', c6000_i2s_audio_test)
test('Host Link Scope and Fox Hunt Test', hostlink_scope_test)
test('Host Link KISS Test', hostlink_kiss_test)
test('Chess Test', chess_test)
test('Games Test', games_test)
test('Game Link Test', game_link_test)
test('DMR Network Tools Test', dmr_net_test)
# Two radios play in real time: the cases side by side
foreach game : ['play chess', 'play chess over a bad channel',
                'play four in a row', 'race and compare the scores',
                'play pong']
  test('Two radios ' + game, ui_games_test,
       args : ['Two radios ' + game], timeout : 120)
endforeach
test('Games Screen Test', ui_games_test, args : ['~Two radios*'])
test('Thread Watch Test', thread_watch_test)
test('File System Test', fs_test)
test('Settings File Test', settings_file_test)
test('Config File Test', config_file_test)
test('Settings Profile Test', profile_test)
test('Shortcut Test', shortcut_test)
test('Zone Place Test', zone_place_test)
test('Codeplug CSV Test', codeplug_csv_test)
test('Packing Test', lzpack_test)
test('File Transfer Test', filexfer_test)
test('Spare pieces', erasure_test)
test('Files for many radios', fileshare_test)
test('File Transfer Session Test', xfer_test)
test('Zone Share Test', zone_share_test)
test('OOK Presets Test', ook_presets_test)
test('Waypoints Test', waypoints_test)
test('Decimal Number Test', parse_decimal_test)
test('Satellites Test', satellites_test)
test('Map Test', map_test)
test('Radar Test', radar_test)
test('Audio Spectrum Test', audio_spectrum_test)
test('QR Code Test', qr_test)
test('Fox History Test', fox_history_test)
test('Idle Power Off Test', idle_off_test)
test('Volume Test', volume_test)
test('Safe Start Test', safe_start_test)
test('Night Theme Test', theme_auto_test)
test('Battery Log Test', battery_log_test)
test('Sun and Locator Test', sun_locator_test)
test('Position Test', position_test)
test('Missed Calls Test', missed_calls_test)
test('Morse Trainer Test', morse_trainer_test)
test('Parrot Test', parrot_test)
test('Hotspot Test', hotspot_test)
test('Text Gateway Test', gateway_test)
test('Recorder Overs Test', recorder_over_test)
test('Power Cut Test', power_cut_test, timeout : 180)
test('One-Time Codes Test', totp_test)
test('Emergency Tools Test', emcom_test)
test('Over Report Test', over_report_test)
test('Repeaters Test', repeaters_test)
test('Messenger Contacts Test', msg_contacts_test)
test('SSTV Image Test', sstv_image_test)
test('POCSAG RX Test', pocsag_rx_test)
test('Codeplug Edit Test', cps_edit_test)
test('Channel Save Test', channel_save_test)
test('Channel Digits Test', channel_digits_test)
test('SMS Inbox File Test', sms_file_test, timeout : 120) # ~25 s, a full ring
test('User Database Test', userdb_test)
test('M17 Address Test', m17_address_test)
test('Voice Words Test', voice_words_test)
test('Voice Data Test', voice_data_test)
test('M17 Destinations Test', m17_dest_test)
test('SSTV Save Test', sstv_save_test)
test('File Path Test', fs_path_test)
test('BMP Test', bmp_test)
test('Tools Test', tools_test)
test('Text Edit Test', text_edit_test)
test('File Browser Test', file_browser_test)
test('Log Test', log_test)
test('Recording File Test', rec_file_test)
test('IMA ADPCM Test', ima_adpcm_test)
test('Recorder Queue Test', rec_queue_test)
test('Recorder Capture Test', rec_capture_test)
test('Host Link FS Test', hostlink_fs_test)
test('Codeplug File Test', cps_fs_test)
test('Host Link Codeplug Test', hostlink_cps_test)
test('Host link settings Test', hostlink_config_test)
test('USB Files Sync Test', usb_sync_test)
test('Settings Save Test', settings_save_test)
test('MTP Test', mtp_test)
test('NCM Test', ncm_test)
test('Network Card Test', netcard_test)
test('Network Bridge Test', netbridge_test)
test('Web Server Test', http_server_test)
test('HTTP Parts Test', http_test)
test('Network Services Test', net_services_test)
test('Network Services By Radio Test', net_air_test)
test('Radio And PC On One ID Test', net_address_share_test)
test('Remote Status Test', remote_status_test)
test('Network Guard Test', net_guard_test)
test('Network Password Test', net_auth_test)
test('TCP Server Test', tcp_test)
test('DNS Client Test', dns_test)
test('Network Socket Test', net_socket_test)
test('URL Test', url_test)
test('HTTP Client Test', http_client_test)
test('Browser Test', browser_test)
test('Network Console Test', net_console_test)
test('Network Terminal Test', net_term_test)
test('Network Talk Test', net_talk_test)
test('Network Board Test', net_board_test)
test('HTML Text Test', html_text_test)
test('SHA-256 Test', sha256_test)
test('AES-256 Test', aes256_test)
test('Message Encryption Test', msg_crypt_test)
test('M17 fast packet frames', m17_fast_test)
test('M17 confirmed packets', m17_arq_test)
test('M17 packets confirmed together', m17_bundle_test)
test('M17 automatic speed', m17_speed_test)
test('DMR UDP headers', dmr_udp_test)
test('Compressed IP packets', net_pack_test)
test('Selcall Decoder', selcall_decoder_test)
test('DTMF Receive and Code Squelch Test', dtmf_rx_test)
test('FM Caller ID', fm_rxid_test)
test('MDC1200 and FleetSync', msk_id_test)
test('USB Sound Without Memory', usb_sound_no_memory_test)
test('Settings Table Test', settings_table_test)
test('Theme Test', theme_test)
test('Audio Rate Test', audio_rate_test)
test('USB Sound Test', usb_sound_test)
test('Converter Test', converter_test)
test('RX Filter Test', rx_filter_test)
test('FM RX Filter Path', fm_rx_filter_test)
test('Noise Squelch Test', noise_squelch_test)
test('Help Test', help_test)
test('M17 Baseband Replay Test', m17_replay_test, timeout : 120) # ~40 s in CI with coverage
test('Settings Storage Test', settings_storage_test)
test('Band Plan Test', bandplan_test)
test('Event Log Test', eventlog_test)
test('Script Engine Test', script_test)
test('Demo Scripts Test', demo_scripts_test)
test('Script Guard Test', script_guard_test)
test('Script Commands Test', script_cmd_test)
test('GPX Test', gpx_test)
test('GPS Trip Test', gps_trip_test)
test('GPS Survey Test', gps_survey_test)
test('Embedded Voice Prompts Test', voice_prompts_embedded_test)
test('Filesystem Voice Prompts Test', voice_prompts_filesystem_test,
     workdir : meson.project_source_root())
test('Over Log Test', overlog_test)
test('Over Log Selcall Test', overlog_selcall_test)
