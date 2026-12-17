# Function index (cross-version decompile matrix)

Searchable index of the AArch64 user-space binaries in the ZV300 (Goggles N3), ZV900 (Goggles 2) and ZV902 (Goggles 3) system images. Every function below was decompiled with Ghidra headless from the decrypted images, normalised (comments and whitespace stripped, Ghidra-local identifiers replaced positionally) and hashed, so the same routine can be followed across firmware releases.

## What is in here

- `index/<version>.csv.gz` — one row per function: `binary,addr,addr_hex,size,hash,name`.
- Addresses are ELF virtual addresses inside that specific binary, not file offsets and not absolute device addresses.
- `hash` is the normalised body hash; identical hashes across versions mean the function body did not change.
- Ghidra-generated placeholder names (`FUN_…`, `thunk_…`, `switchD_…`) are kept so the table is complete, but only real symbols are meaningful for searching.

## Coverage

| Version | Device / build | Binaries | Functions | Named symbols | Index file |
|---|---|---:|---:|---:|---|
| `fw-0112` | Goggles N3 (ZV300) 01.00.0112 | 587 | 378,711 | 364,715 | [`fw-0112.csv.gz`](index/fw-0112.csv.gz) |
| `fw-0200` | Goggles N3 (ZV300) 01.00.0200 | 587 | 378,711 | 364,715 | [`fw-0200.csv.gz`](index/fw-0200.csv.gz) |
| `fw-0300` | Goggles N3 (ZV300) 01.00.0300 | 587 | 379,005 | 365,005 | [`fw-0300.csv.gz`](index/fw-0300.csv.gz) |
| `fw-0400` | Goggles N3 (ZV300) 01.00.0400 | 587 | 379,006 | 365,006 | [`fw-0400.csv.gz`](index/fw-0400.csv.gz) |
| `fw-0500` | Goggles N3 (ZV300) 01.00.0500 | 587 | 379,534 | 365,538 | [`fw-0500.csv.gz`](index/fw-0500.csv.gz) |
| `fw-0600` | Goggles N3 (ZV300) 01.00.0600 | 587 | 379,733 | 365,736 | [`fw-0600.csv.gz`](index/fw-0600.csv.gz) |
| `fw-1000` | Goggles N3 (ZV300) 01.00.1000 | 588 | 384,881 | 370,880 | [`fw-1000.csv.gz`](index/fw-1000.csv.gz) |
| `fw-1400zv902` | Goggles 3 (ZV902) 01.00.1400 | 845 | 529,974 | 509,400 | [`fw-1400zv902.csv.gz`](index/fw-1400zv902.csv.gz) |
| `zv300-0900` | Goggles N3 (ZV300) 01.00.0900 | 587 | 381,547 | 367,738 | [`zv300-0900.csv.gz`](index/zv300-0900.csv.gz) |
| `zv900-0105` | Goggles 2 (ZV900) V01.05 / build 10.00.70.96 | 148 | 117,761 | 87,899 | [`zv900-0105.csv.gz`](index/zv900-0105.csv.gz) |

The index covers **3,688,863 functions** in **5,690 binaries**.
Across the N3 and G3 releases, **80,381** functions have matching normalized bodies.

The ZV900 binaries come from one device build. The public packages examined
were sealed with `UFIE`. With only one ZV900 build indexed, comparisons across
G2 releases remain open. The same normalization supports comparison with
shared N3 and G3 libraries such as `libc`, `libduml_*` and `libcrypto`.

## Binaries covered

| Binary | Surface |
|---|---|
| `TAppEncoder` |  |
| `aaa_perf_test` |  |
| `acpi` |  |
| `adb` |  |
| `adbd` | ADB daemon (debug bridge, root shell surface) |
| `adp5589-keys.ko` |  |
| `amt_test_cmd` |  |
| `android.hardware.configstore_1.0.so` |  |
| `android.hardware.configstore_1.1-service` |  |
| `android.hardware.configstore_1.1.so` |  |
| `android.hardware.keymaster_3.0.so` |  |
| `android.hardware.keymaster_4.0.so` |  |
| `android.system.net.netd_1.0.so` |  |
| `android.system.net.netd_1.1.so` |  |
| `as7341.ko` |  |
| `as7341_link_test` |  |
| `ask_dsp_driver.ko` |  |
| `ask_dsp_pm.ko` |  |
| `atmel_mxt_ts.ko` |  |
| `avdtptest` |  |
| `avinfo` |  |
| `avtest` |  |
| `binderDriverInterfaceTest` |  |
| `binderLibTest` |  |
| `blkid` |  |
| `bluealsa` |  |
| `bluetooth.ko` |  |
| `bluetoothctl` |  |
| `bluetoothd-main` |  |
| `bneptest` |  |
| `boot_control` |  |
| `brload` |  |
| `bt_light_bluez_app` |  |
| `btmgmt` |  |
| `btmon` |  |
| `btmon@xbin` |  |
| `btproxy` |  |
| `c2d_ut` |  |
| `cam_dt_cmdline` |  |
| `camecg_drv.ko` |  |
| `cfg80211.ko` |  |
| `check_secure_debug` |  |
| `cmd` |  |
| `codec_cdma_e3t.ko` |  |
| `codec_h264e_e3t.ko` |  |
| `codec_h265e_e3t.ko` |  |
| `codec_pm.ko` |  |
| `codec_r2t_e3t.ko` |  |
| `codec_yuv_generator` |  |
| `coredump_monitor` |  |
| `crash_dump64` |  |
| `dbus-daemon` |  |
| `dd` |  |
| `dds_loading_test` |  |
| `dds_memleak_test` |  |
| `dds_top5test` |  |
| `dds_toptest_matching_reboot` |  |
| `debuggerd` |  |
| `designware_i2s.ko` |  |
| `dji-hpm.ko` |  |
| `dji_agent` | DJI agent service |
| `dji_amt` | DJI AMT service |
| `dji_arhome` |  |
| `dji_audio` |  |
| `dji_blackbox` | Blackbox logging and export paths |
| `dji_camera3` |  |
| `dji_charger` |  |
| `dji_cht` |  |
| `dji_config_store` |  |
| `dji_cst` |  |
| `dji_engpc` |  |
| `dji_fcali_test` |  |
| `dji_fd_test` |  |
| `dji_filter_test` |  |
| `dji_fnm_test` |  |
| `dji_ftpd` |  |
| `dji_fulldump` |  |
| `dji_fw_verify` | Firmware signature verification |
| `dji_gcov` |  |
| `dji_gdc2.ko` |  |
| `dji_gdc2_test` |  |
| `dji_gfsk_agent` |  |
| `dji_glasses` | Goggles display/UI service |
| `dji_hardlink_test` |  |
| `dji_hms` |  |
| `dji_kmemleak` |  |
| `dji_kmsg` |  |
| `dji_mb_ctrl` |  |
| `dji_mctf_test` |  |
| `dji_media_player` |  |
| `dji_media_server` | Media server |
| `dji_network` | Networking stack |
| `dji_pinmux_check` |  |
| `dji_player_gtest` |  |
| `dji_player_performance_test` |  |
| `dji_playerclienttest` |  |
| `dji_plus_media_player_test` |  |
| `dji_ppt` |  |
| `dji_sdrs_agent` | SDR agent (radio control) |
| `dji_sec` | Security policy / SELinux glue |
| `dji_sw_uav` |  |
| `dji_sys` | Main system service (largest DJI surface) |
| `dji_update_engine` |  |
| `dji_upgrade` | Upgrade path |
| `dji_wifi_cli` |  |
| `dji_wl.ko` |  |
| `dji_wlm` |  |
| `dnsmasq` |  |
| `dsp_dma_test` |  |
| `dsp_frwk_test` |  |
| `dspf_clt` |  |
| `duml_googletest` |  |
| `dumpexfat` |  |
| `dumpsys` |  |
| `duss_shell` |  |
| `e2fsck` |  |
| `e2fsdroid` |  |
| `e3t_h264_testenc` |  |
| `e3t_hevc_testenc` |  |
| `e3t_venc_test` |  |
| `ecc.ko` |  |
| `ecdh_generic.ko` |  |
| `ecx337aa.ko` |  |
| `esdd_test` |  |
| `ew_platform_gtest` |  |
| `ew_platform_gtest_2d3d` |  |
| `ew_test_tool` |  |
| `exfatfsck` |  |
| `fastboot` |  |
| `fg_pm` |  |
| `flatc` |  |
| `fs_pil_clocksource.ko` |  |
| `gdbserver` |  |
| `gps.default.so` |  |
| `gps_demo` |  |
| `gs_vr_pointer_test` |  |
| `gspca_main.ko` |  |
| `haltest` |  |
| `hci_uart.ko` |  |
| `hciattach` |  |
| `hciconfig` |  |
| `hciconfig@xbin` |  |
| `hcidump` |  |
| `hcitool` |  |
| `hdmi_lt9611.ko` |  |
| `hi556_test` |  |
| `hostapd` |  |
| `hostapd_cli` |  |
| `icc_chnl.ko` |  |
| `idlestat` |  |
| `ip` |  |
| `ip6tables` |  |
| `iperf3` |  |
| `iptables` |  |
| `iriscfg` |  |
| `irisdbgc` |  |
| `irisdbgd` |  |
| `isp_reg_read` |  |
| `iw` |  |
| `iwnpi` |  |
| `jq` |  |
| `jshon` |  |
| `kexec` |  |
| `kheaders.ko` |  |
| `ktop_parser` |  |
| `l2ping` |  |
| `l2test` |  |
| `l3ej03110a.ko` |  |
| `latencytop` |  |
| `ld-android.so` |  |
| `leds-pwm.ko` |  |
| `lib264_drv.so` |  |
| `libAACdec.so` |  |
| `libAACenc.so` |  |
| `libDjiMediaPlayer.so` |  |
| `libDjiMediaPlayerServer.so` |  |
| `libFlightRecordEngine.so` |  |
| `libLLVM_android.so` |  |
| `libMediaBase.so` |  |
| `libMediaPipeBuilder.so` |  |
| `libMediaRecorderClient.so` |  |
| `libMediaRecorderServer.so` |  |
| `libMediaServerCommon.so` |  |
| `libMediaSimulatorLinker.so` |  |
| `libMediaStorageManager.so` |  |
| `libODPro.so` |  |
| `libOmxAudioServiceOutput.so` |  |
| `libOmxC2dCompositor.so` |  |
| `libOmxCamDispEngSink.so` |  |
| `libOmxClock.so` |  |
| `libOmxConverter.so` |  |
| `libOmxConverterEng.so` |  |
| `libOmxCore.so` |  |
| `libOmxDispSink.so` |  |
| `libOmxDspProjector.so` |  |
| `libOmxDuss.so` |  |
| `libOmxEagleC2d.so` |  |
| `libOmxFFCodec.so` |  |
| `libOmxFFDemuxer.so` |  |
| `libOmxFFNetDemuxer.so` |  |
| `libOmxFFmuxer.so` |  |
| `libOmxFakeVideoSink.so` |  |
| `libOmxFileSink.so` |  |
| `libOmxFileSource.so` |  |
| `libOmxFramerateAdapter.so` |  |
| `libOmxGdcProcessor.so` |  |
| `libOmxGraph.so` |  |
| `libOmxLastDurRemux.so` |  |
| `libOmxLcdcWBSource.so` |  |
| `libOmxLiveDispSink.so` |  |
| `libOmxMctfProcessor.so` |  |
| `libOmxMdc.so` |  |
| `libOmxMdcSenderSink.so` |  |
| `libOmxMdcSource.so` |  |
| `libOmxMultiFileSource.so` |  |
| `libOmxPanoVideoSink.so` |  |
| `libOmxPerfDemuxer.so` |  |
| `libOmxPlayer.so` |  |
| `libOmxRecorder.so` |  |
| `libOmxRtptsDemuxer.so` |  |
| `libOmxSplitter.so` |  |
| `libOmxThumbNailGen.so` |  |
| `libOmxUvcSink.so` |  |
| `libOmxVC8000DCodec.so` |  |
| `libOmxVC8000Enc.so` |  |
| `libOmxVideo3DSplitter.so` |  |
| `libOmxVideoScheduler.so` |  |
| `libOmxVsiJpegEncoder.so` |  |
| `libOmxWlSink.so` |  |
| `libOmxWlVdecSource.so` |  |
| `libWorkModeDmp.so` |  |
| `libWorkModeLiveview.so` |  |
| `libWorkModeLocalPlayback.so` |  |
| `libWorkModeRemotePlayback.so` |  |
| `libWorkModeSimulator.so` |  |
| `libWorkModeUvcOnly.so` |  |
| `libWorkModeWifiBroadcast.so` |  |
| `lib_cam_acc_base.so` |  |
| `lib_eigen.so` |  |
| `lib_frog_e3t_zv902_native.so` |  |
| `lib_frog_hal.so` |  |
| `lib_gdc_creategrid.so` |  |
| `lib_hal_dji_gdc.so` |  |
| `lib_hal_dji_ycc.so` |  |
| `lib_hal_fd.so` |  |
| `lib_hal_gdc.so` |  |
| `lib_hal_hardlink.so` |  |
| `lib_hal_mctf.so` |  |
| `lib_hal_stitch.so` |  |
| `lib_hal_vtx.so` |  |
| `lib_mdev.so` |  |
| `lib_mediactl.so` |  |
| `lib_usb_transfer.so` |  |
| `lib_vc_decoder.so` |  |
| `lib_vc_encoder.so` |  |
| `libaaa.so` |  |
| `libadj_base.so` |  |
| `libadsb_util.so` |  |
| `libaio.so` |  |
| `libalgo_share.so` |  |
| `libamt_util.so` |  |
| `libandroid_net.so` |  |
| `libapp_flight_record.so` |  |
| `libapp_util.so` |  |
| `libapu.so` |  |
| `libapu_play.so` |  |
| `libapuapi.so` |  |
| `libasound.so` |  |
| `libasrclient.so` |  |
| `libaudioclient.so` |  |
| `libaudioservice.so` |  |
| `libavcodec.so` |  |
| `libavfilter.so` |  |
| `libavformat.so` |  |
| `libavutil.so` |  |
| `libbacktrace.so` |  |
| `libbase.so` |  |
| `libbattery_record.so` |  |
| `libbinder.so` |  |
| `libbpf.so` |  |
| `libbt-sprd-vendor.so` |  |
| `libbt-sprd_eut.so` |  |
| `libbt-sprd_suite.so` |  |
| `libbufferque.so` |  |
| `libc++.so` |  |
| `libc++_shared.so` |  |
| `libc.so` |  |
| `libc2d_eng.so` |  |
| `libcam_util.so` |  |
| `libcap.so` |  |
| `libcgroup_hal.so` |  |
| `libcgrouprc.so` |  |
| `libclang_rt.asan-aarch64-android.so` |  |
| `libclang_rt.ubsan_standalone-aarch64-android.so` |  |
| `libcmediabinder.so` |  |
| `libcodec_debug_hub.so` |  |
| `libcrypto.so` |  |
| `libcrypto_utils.so` |  |
| `libcurl.so` |  |
| `libcutils.so` |  |
| `libdbus.so` |  |
| `libdcam_2d_hw.so` |  |
| `libdcam_async_muxer_stream_filter.so` |  |
| `libdcam_async_raw_fusion_rltm_stream_filter.so` |  |
| `libdcam_async_raw_stack_stream_filter.so` |  |
| `libdcam_audio_frwk.so` |  |
| `libdcam_audio_writer.so` |  |
| `libdcam_audiodev.so` |  |
| `libdcam_awb_recali_stream_filter.so` |  |
| `libdcam_base.so` |  |
| `libdcam_base_frame_picker_stream_filter.so` |  |
| `libdcam_base_test_util.so` |  |
| `libdcam_cam_info_e3t_zv902.so` |  |
| `libdcam_camdev.so` |  |
| `libdcam_camera_service_client.so` |  |
| `libdcam_camera_service_server.so` |  |
| `libdcam_capture_strategy.so` |  |
| `libdcam_chip_port.so` |  |
| `libdcam_common_filter.so` |  |
| `libdcam_container_cache_link_node.so` |  |
| `libdcam_cp_adj.so` |  |
| `libdcam_crash_log.so` |  |
| `libdcam_cs_async_resp.so` |  |
| `libdcam_cs_binder_proxy.so` |  |
| `libdcam_cs_camera_state.so` |  |
| `libdcam_cs_cbb.so` |  |
| `libdcam_cs_cbb_storage.so` |  |
| `libdcam_cs_duss_proxy.so` |  |
| `libdcam_cs_pb_state.so` |  |
| `libdcam_cs_storage_mgr.so` |  |
| `libdcam_cs_storage_mgr_server.so` |  |
| `libdcam_cs_topmode_common_hyperlapse.so` |  |
| `libdcam_cs_topmode_common_still.so` |  |
| `libdcam_cs_topmode_common_video.so` |  |
| `libdcam_cs_topmode_pano_still.so` |  |
| `libdcam_cs_topmode_quickshot_video.so` |  |
| `libdcam_cus_binder_client.so` |  |
| `libdcam_ddr_trace.so` |  |
| `libdcam_demuxer.so` |  |
| `libdcam_dewarp_gdc_stitching.so` |  |
| `libdcam_disp_e3t_lcdc.so` |  |
| `libdcam_disp_mp.so` |  |
| `libdcam_disp_null.so` |  |
| `libdcam_disp_stream_share_client.so` |  |
| `libdcam_disp_wl.so` |  |
| `libdcam_dng_file_writer.so` |  |
| `libdcam_dng_md_pack_stream_filter.so` |  |
| `libdcam_drone_engine.so` |  |
| `libdcam_dsp_manager_link_node.so` |  |
| `libdcam_dump_frame_stream_filter.so` |  |
| `libdcam_dump_register.so` |  |
| `libdcam_duss_protocol_util.so` |  |
| `libdcam_duss_rpc.so` |  |
| `libdcam_e3t_zv902_sysmode_proxy.so` |  |
| `libdcam_em_ctrl.so` |  |
| `libdcam_et_container.so` |  |
| `libdcam_event_client_pool.so` |  |
| `libdcam_extention_node_util.so` |  |
| `libdcam_fcali.so` |  |
| `libdcam_fcali_base.so` |  |
| `libdcam_fcali_loader_extri_compatible_fct_test_only.so` |  |
| `libdcam_fcali_loader_extri_per_unit_fct_test_only.so` |  |
| `libdcam_fcali_loader_imu_fct_test_only.so` |  |
| `libdcam_fcali_loader_intri_compatible_fct_test_only.so` |  |
| `libdcam_fcali_loader_intri_golden_fct_test_only.so` |  |
| `libdcam_fcali_loader_intri_per_unit_fct_test_only.so` |  |
| `libdcam_fcali_loader_surveying_dewarp_fct_test_only.so` |  |
| `libdcam_filter_test_base.so` |  |
| `libdcam_fnm.so` |  |
| `libdcam_fnm_dcf2.so` |  |
| `libdcam_fnm_ent2.so` |  |
| `libdcam_frame_generate.so` |  |
| `libdcam_frwk.so` |  |
| `libdcam_hms_product.so` |  |
| `libdcam_hook.so` |  |
| `libdcam_ienc_jpeg.so` |  |
| `libdcam_ienc_sw.so` |  |
| `libdcam_image_file_writer_base.so` |  |
| `libdcam_imu_handle_link_node.so` |  |
| `libdcam_iq_module.so` |  |
| `libdcam_isp_statistics_filter_test.so` |  |
| `libdcam_isp_statistics_stream_filter.so` |  |
| `libdcam_jpeg_file_writer.so` |  |
| `libdcam_liveview_subscribe_manager.so` |  |
| `libdcam_liveview_transmit_ctrl.so` |  |
| `libdcam_lut_file_manager.so` |  |
| `libdcam_mdc_sender_filter.so` |  |
| `libdcam_media.so` |  |
| `libdcam_media_file_mgr.so` |  |
| `libdcam_media_file_mgr_service.so` |  |
| `libdcam_meta_convert.so` |  |
| `libdcam_metadata_util.so` |  |
| `libdcam_mp4_stream_async_writer.so` |  |
| `libdcam_mp4_stream_writer.so` |  |
| `libdcam_muxer.so` |  |
| `libdcam_muxer_engine.so` |  |
| `libdcam_null_2d.so` |  |
| `libdcam_null_jpeg.so` |  |
| `libdcam_observer.so` |  |
| `libdcam_observer_dsh.so` |  |
| `libdcam_observer_stream_share_client.so` |  |
| `libdcam_pb.so` |  |
| `libdcam_pbdev.so` |  |
| `libdcam_pdmonitor.so` |  |
| `libdcam_pp.so` |  |
| `libdcam_pp_base.so` |  |
| `libdcam_pp_e3t_hiso.so` |  |
| `libdcam_pp_mee_with_low_ev_as_ref_ebh.so` |  |
| `libdcam_pp_raw_stack_16.so` |  |
| `libdcam_protobuf_dbginfo.so` |  |
| `libdcam_protobuf_metadata.so` |  |
| `libdcam_reawb_auto_lsc_stream_filter.so` |  |
| `libdcam_reawb_stream_filter.so` |  |
| `libdcam_record_limit.so` |  |
| `libdcam_remuxer.so` |  |
| `libdcam_resource_package_util.so` |  |
| `libdcam_sanity_chker.so` |  |
| `libdcam_scap2_reprocess_filter.so` |  |
| `libdcam_scap3_capeng.so` |  |
| `libdcam_scap3_strategy_link_node.so` |  |
| `libdcam_scap_util.so` |  |
| `libdcam_shooter_base_still.so` |  |
| `libdcam_shooter_raw_reprocess.so` |  |
| `libdcam_shooter_still_common.so` |  |
| `libdcam_shooter_still_general.so` |  |
| `libdcam_shooter_video_multi.so` |  |
| `libdcam_shooter_video_quick_shot.so` |  |
| `libdcam_shooter_video_single.so` |  |
| `libdcam_splitter_stream_av_sync_writer.so` |  |
| `libdcam_srt_rec_stream_writer.so` |  |
| `libdcam_state_util.so` |  |
| `libdcam_stats_packer_stream_filter.so` |  |
| `libdcam_storage.so` |  |
| `libdcam_storage_dev.so` |  |
| `libdcam_stream_share_client.so` |  |
| `libdcam_subscribe.so` |  |
| `libdcam_tm_usm_interface.so` |  |
| `libdcam_topmode_comm.so` |  |
| `libdcam_tsoi_marker.so` |  |
| `libdcam_unit_test_template.so` |  |
| `libdcam_usm_v2.so` |  |
| `libdcam_venc_filter_test.so` |  |
| `libdcam_venc_h26x.so` |  |
| `libdcam_video_protobuf_decode.so` |  |
| `libdcam_watermark_sync_stream_filter.so` |  |
| `libdcamecg_process.so` |  |
| `libdcs.so` |  |
| `libdebuggerd_client.so` |  |
| `libdfb_utils.so` |  |
| `libdiskconfig.so` |  |
| `libdisp_eng.so` |  |
| `libdji_crypto_lib.so` |  |
| `libdji_fw_verify_util.so` |  |
| `libdji_gcov.so` |  |
| `libdji_kcapi.so` |  |
| `libdji_sec.so` |  |
| `libdji_secure.so` |  |
| `libdl.so` |  |
| `libdlna_cast.so` |  |
| `libdsp_frwk.so` |  |
| `libduml_async_remux.so` |  |
| `libduml_audio.so` |  |
| `libduml_bb_struct.so` |  |
| `libduml_databuffer.so` |  |
| `libduml_dev_hb.so` |  |
| `libduml_disp_iq.so` |  |
| `libduml_dn.so` |  |
| `libduml_dsocket.so` |  |
| `libduml_f2d.so` |  |
| `libduml_fastrtps.so` |  |
| `libduml_fb.so` |  |
| `libduml_ffremux.so` |  |
| `libduml_frwk.so` |  |
| `libduml_frwk_v1_struct.so` |  |
| `libduml_hal.so` |  |
| `libduml_hal_cam.so` |  |
| `libduml_media.so` |  |
| `libduml_mux_databuffer.so` |  |
| `libduml_orte.so` |  |
| `libduml_osal.so` |  |
| `libduml_payload.so` |  |
| `libduml_rpc.so` |  |
| `libduml_shineIO.so` |  |
| `libduml_util.so` |  |
| `libduml_util_container.so` |  |
| `libduml_vcodec.so` |  |
| `libeagle_md_up.so` |  |
| `libengpc_adapt.so` |  |
| `libew_animation_test.so` |  |
| `libew_display_test.so` |  |
| `libew_gls.so` |  |
| `libew_render_test_soft.so` |  |
| `libew_scenario_test.so` |  |
| `libewaddons_bufferpool.so` |  |
| `libewbsp_gfx_sender.so` |  |
| `libewbsp_usbeng.so` |  |
| `libewbsp_video_receiver.so` |  |
| `libewnativelog.11.00.so` |  |
| `libewnativelog.so` |  |
| `libewplatform_unity.so` |  |
| `libewrte_gfx_soft.11.00.so` |  |
| `libewrte_gfx_soft.9.30.so` |  |
| `libewrte_gfx_soft_ttfe.11.00.so` |  |
| `libexif.so` |  |
| `libext2_blkid.so` |  |
| `libext2_com_err.so` |  |
| `libext2_e2p.so` |  |
| `libext2_misc.so` |  |
| `libext2_quota.so` |  |
| `libext2_uuid.so` |  |
| `libext2fs.so` |  |
| `libext4_utils.so` |  |
| `libf2fs_sparseblock.so` |  |
| `libfast2d.so` |  |
| `libfast2d_utils.so` |  |
| `libffi-3.4.4.so` |  |
| `libffmpeg4.so` |  |
| `libfg_pm.so` |  |
| `libfw_util.so` |  |
| `libfw_util_ca.so` |  |
| `libgdbus.so` |  |
| `libgfxreceiver.so` |  |
| `libgio.so` |  |
| `libglib-2.0.so` |  |
| `libgnssmgt.so` |  |
| `libhardware.so` |  |
| `libhardware_legacy.so` |  |
| `libhevc_enc.so` |  |
| `libhevc_utility.so` |  |
| `libhidlbase.so` |  |
| `libhidltransport.so` |  |
| `libhwbinder.so` |  |
| `libhwminijail.so` |  |
| `libimageloader.so` |  |
| `libimu_cali_fusion.so` |  |
| `libion.so` |  |
| `libiprouteutil.so` |  |
| `libipu35.so` |  |
| `libjansson.so` |  |
| `libjnigraphics.so` |  |
| `libjpeg.so` |  |
| `libjwt.so` |  |
| `libkeymaster4support.so` |  |
| `libkeystore-engine.so` |  |
| `libkeystore_aidl.so` |  |
| `libkeystore_binder.so` |  |
| `libkeystore_parcelables.so` |  |
| `libkeyutils.so` |  |
| `liblcsagent.so` |  |
| `liblcscp.so` |  |
| `liblcsmgt.so` |  |
| `liblcswbxml2.so` |  |
| `liblog.so` |  |
| `liblog_denied.so` |  |
| `liblog_util.so` |  |
| `liblogcat.so` |  |
| `liblogwrap.so` |  |
| `liblte.so` |  |
| `liblw_compositor.so` |  |
| `liblw_compositor_wrapper.so` |  |
| `liblz4.so` |  |
| `liblzma.so` |  |
| `libm.so` |  |
| `libmctf_comm.so` |  |
| `libmdcbuffer.so` |  |
| `libmdcclient.so` |  |
| `libmdcserver.so` |  |
| `libmdnssd.so` |  |
| `libmedia_file_client.so` |  |
| `libmedia_file_server.so` |  |
| `libmedia_player_local.so` |  |
| `libmedia_player_remote.so` |  |
| `libmedia_player_service.so` |  |
| `libmediabinder.so` |  |
| `libmediafile.so` |  |
| `libmf_fnm_cinema2.so` |  |
| `libmf_fnm_common.so` |  |
| `libmf_fnm_dcf2.so` |  |
| `libmf_fnm_ent2.so` |  |
| `libminijail.so` |  |
| `libmirror_control.so` |  |
| `libnanopb-proto3-32bit.so` |  |
| `libnavcore.so` |  |
| `libncurses.so` |  |
| `libneptune.so` |  |
| `libnetd_client.so` |  |
| `libnetdaidl.so` |  |
| `libnetdutils.so` |  |
| `libnetlink.so` |  |
| `libnetutils.so` |  |
| `libnl.so` |  |
| `libopencv_java3.so` |  |
| `libpackagelistparser.so` |  |
| `libpagemap.so` |  |
| `libpcap.so` |  |
| `libpcre.so` |  |
| `libpcre2.so` |  |
| `libpcrecpp.so` |  |
| `libperf_trace.so` |  |
| `libperfmgr.so` |  |
| `libplatinum.so` |  |
| `libplist.so` |  |
| `libplt-dm.so` |  |
| `libplt-extras.so` |  |
| `libpower.so` |  |
| `libprocessgroup.so` |  |
| `libprocessgroup_setup.so` |  |
| `libprocinfo.so` |  |
| `libprof_utils.so` |  |
| `libprofiler_server.so` |  |
| `libprofiler_server_wrapper.so` |  |
| `libprofiler_transfer.so` |  |
| `libprotobuf-cpp-full.so` |  |
| `libprotobuf-cpp-lite.so` |  |
| `libproxy_nn_client.so` |  |
| `libpwirisPCSce.so` |  |
| `libpwirismcfcheck.so` |  |
| `libpwirispq.so` |  |
| `libpyrd_gen_comm.so` |  |
| `libqtaguid.so` |  |
| `libquicklz.so` |  |
| `librank` |  |
| `librcam.so` |  |
| `libreadline.so` |  |
| `libreg_dump_api.so` |  |
| `librtmp.so` |  |
| `librtpts_demuxer.so` |  |
| `libsbc.so` |  |
| `libsec_util.so` |  |
| `libselinux.so` |  |
| `libsensor_hi556.so` |  |
| `libsensor_imx577.so` |  |
| `libsensor_imx989.so` |  |
| `libsensor_ov48c40.so` |  |
| `libsensor_ov5675.so` |  |
| `libsensor_phy.so` |  |
| `libsepol.so` |  |
| `libsparse.so` |  |
| `libsqlite.so` |  |
| `libsqlite3pp.so` |  |
| `libssl.so` |  |
| `libstandard_md_up.so` |  |
| `libstandard_v2_md_up.so` |  |
| `libsubdev_md_up.so` |  |
| `libsupl.so` |  |
| `libsuspend.so` |  |
| `libswresample.so` |  |
| `libswscale.so` |  |
| `libsysmode_util.so` |  |
| `libsysutils.so` |  |
| `libteec.so` |  |
| `libtest_cam.so` |  |
| `libtinyalsa.so` |  |
| `libtomcrypt.so` |  |
| `libtommath.so` |  |
| `libuinput_utils.so` |  |
| `libunrd.so` |  |
| `libunwind.so` |  |
| `libunwindstack.so` |  |
| `libupgrade_common.so` |  |
| `libupgrade_commu_demo.so` |  |
| `libupgrade_communication.so` |  |
| `libupgrade_core_test.so` |  |
| `libupgrade_event.so` |  |
| `libupgrade_init.so` |  |
| `libupgrade_module_mngr.so` |  |
| `libupgrade_product.so` |  |
| `libupgrade_register.so` |  |
| `libupgrade_status_control.so` |  |
| `libupgrade_status_push.so` |  |
| `libupgrade_upgrade.so` |  |
| `liburing.so` |  |
| `libusb.so` |  |
| `libusbmuxd.so` |  |
| `libutils.so` |  |
| `libutilscallstack.so` |  |
| `libv2_sdk.so` |  |
| `libvenc_util.so` |  |
| `libvndksupport.so` |  |
| `libwifi_cast_base.so` |  |
| `libwifieut_m3.so` |  |
| `libwirelessmicclient.so` |  |
| `libwl_codec.so` |  |
| `libwlm.so` |  |
| `libwlm_liveview.so` |  |
| `libwlm_log.so` |  |
| `libwpa_client.so` |  |
| `libwpa_helper.so` |  |
| `libxml2.so` |  |
| `libz.so` |  |
| `linker64` |  |
| `llvm-symbolizer` |  |
| `lmkd` |  |
| `log_sz_limit` |  |
| `logcat` |  |
| `logd` |  |
| `logwrapper` |  |
| `mac80211.ko` |  |
| `make_f2fs` |  |
| `makedumpfile` |  |
| `mcaptest` |  |
| `mctf_perf_test` |  |
| `media-launch-1.0` |  |
| `media_storage_unit_test` |  |
| `memory_monitor` |  |
| `mke2fs` |  |
| `mkexfat` |  |
| `mmc_utils` |  |
| `ndc` |  |
| `netd` |  |
| `od_drv.ko` |  |
| `odcma_drv.ko` |  |
| `omx_comptest` |  |
| `omx_coretest` |  |
| `omx_dsp_projector_test` |  |
| `omx_gdcprocess_test` |  |
| `omx_graphcfg` |  |
| `omx_playertest` |  |
| `omx_recordtest` |  |
| `omx_sinktest` |  |
| `omx_srctest` |  |
| `omx_thumb_gen_test` |  |
| `perf` |  |
| `pg_tool` |  |
| `pinctrl_tool` |  |
| `ping` |  |
| `ping6` |  |
| `pp_perf_test` |  |
| `procmem` |  |
| `procrank` |  |
| `proresenc_mod.ko` |  |
| `rctest` |  |
| `reboot` |  |
| `rfcomm` |  |
| `schd-dbg` |  |
| `sdptool` |  |
| `secilc` |  |
| `service` |  |
| `servicemanager` |  |
| `sfh7776.ko` |  |
| `sgdisk` |  |
| `sh` |  |
| `showmap` |  |
| `showslab` |  |
| `simpleperf` |  |
| `sload_f2fs` |  |
| `snd-hwdep.ko` |  |
| `snd-rawmidi.ko` |  |
| `snd-soc-aw87519.ko` |  |
| `snd-soc-aw881xx.ko` |  |
| `snd-soc-aw8896.ko` |  |
| `snd-soc-cs47l35.ko` |  |
| `snd-soc-dji-dummy-codec.ko` |  |
| `snd-soc-es7210.ko` |  |
| `snd-soc-nau8540.ko` |  |
| `snd-soc-nau8821.ko` |  |
| `snd-soc-simple-card-utils.ko` |  |
| `snd-soc-simple-card.ko` |  |
| `snd-soc-tlv320aic31xx.ko` |  |
| `snd-usb-audio.ko` |  |
| `snd-usbmidi-lib.ko` |  |
| `spi-nrf52810-rx.ko` |  |
| `spi-slave-nrf52810-rx.ko` |  |
| `spi-slave-wl-mic-rx.ko` |  |
| `spi-wl-mic-rx.ko` |  |
| `sprdbt_tty.ko` |  |
| `sprdwl_ng.ko` |  |
| `ss` |  |
| `ss_dsp_manager` |  |
| `start_load_fpga` |  |
| `storage_io` |  |
| `storage_tracing` |  |
| `strace` |  |
| `stress_dds_test` |  |
| `stress_test_mb_benchmark_local` |  |
| `stress_test_mb_publish_local` |  |
| `stress_test_osal_msgq` |  |
| `su` |  |
| `sys_perf_monitor` |  |
| `sysmode_client` |  |
| `sysmode_test` |  |
| `tc358749.ko` |  |
| `tcpdump` |  |
| `tee-supplicant` |  |
| `test_apu_cap` |  |
| `test_apu_play` |  |
| `test_audio` |  |
| `test_audio_client` |  |
| `test_audio_service` |  |
| `test_binder` |  |
| `test_buzzer` |  |
| `test_cam` |  |
| `test_dds_env` |  |
| `test_demux` |  |
| `test_disp` |  |
| `test_dmp` |  |
| `test_duss_beeper` |  |
| `test_hal_mem` |  |
| `test_hal_storage` |  |
| `test_i2c` |  |
| `test_icc2` |  |
| `test_idec` |  |
| `test_ienc_e2` |  |
| `test_media_file_manager_client` |  |
| `test_media_file_manager_server` |  |
| `test_media_file_parser` |  |
| `test_media_storage` |  |
| `test_mem` |  |
| `test_mux` |  |
| `test_pwm` |  |
| `test_record_client` |  |
| `test_remux` |  |
| `test_rpc_combined` |  |
| `test_spi` |  |
| `test_usb_aoaspeed` |  |
| `test_usb_aoaxfer` |  |
| `test_vdec` |  |
| `test_wl_vdec` |  |
| `tinycap` |  |
| `tinycheck` |  |
| `tinymix` |  |
| `tinypcminfo` |  |
| `tinyplay` |  |
| `tombstoned` |  |
| `tree` |  |
| `unicore_fw_load` |  |
| `unrd` |  |
| `update-binary` |  |
| `upgrade_test` |  |
| `usb_bulk_raw` |  |
| `usb_bulk_xfer_test_v2` |  |
| `usb_bulk_xfer_test_v2_async` |  |
| `usb_bulk_xfer_test_v3` |  |
| `uwe5622_bsp_sdio.ko` |  |
| `v1_memleak_test` |  |
| `vc_decoder.ko` |  |
| `vc_encoder.ko` |  |
| `vc_encoder_pm_jpeg.ko` |  |
| `vold` |  |
| `vold_prepare_subdirs` |  |
| `vsi_h264_testdec` |  |
| `vsi_jpeg_testdec` |  |
| `wait_for_keymaster` |  |
| `wlm_mid_info_dump` |  |
| `wlm_share_info_dump` |  |
| `wms_ipc_dsock.so` |  |
| `wpa_cli` |  |
| `wpa_supplicant` |  |

## Symbols present in every release

Named functions whose normalised body hash is identical in all 9 versions. Good starting points when looking for a hook or a behaviour that survived several OTAs; look up the per-version address in the CSV.

| Function | Body hash |
|---|---|
| `ASN1_item_verify` | `28acd2c0e8b86b6f` |
| `ASN1_item_verify` | `c5022c407d440289` |
| `ASN1_item_verify` | `eacb47e866489f4a` |
| `AdbLogger` | `5100f70a23be0840` |
| `AvbSlotVerify` | `e35c5888dbdb099e` |
| `CallDestructorHooks` | `279f16c4b667321c` |
| `DJIOnceInitImpl` | `f99af3acf5eb17b6` |
| `DJI_ProStruct_Init` | `0f7b408e8cdb0476` |
| `DSA_do_verify` | `0ee2e73f489b60e3` |
| `DSA_verify` | `35c04569251d022d` |
| `DWLPrivateAreaReadByte` | `d9c66fb4c0eb52c5` |
| `DeviceCameraLegacyDjiCameraValue_GetFunc` | `db2b4636a53071fd` |
| `DeviceCameraLegacyDjiCamera_OnGetValue` | `64f2a70e2ff54d00` |
| `DeviceCameraLegacyDjiCamera_OnSetValue` | `fadc12c7d9fc03d7` |
| `DeviceEventTrackLocalPlay_OnGetIsDJIVideo` | `d08d0f11fec673a8` |
| `DeviceFlycontrolGlassesSensorsCaliFgRpmStateActive_GetFunc` | `0aa82b6091367f58` |
| `DeviceFlycontrolGlassesSensorsCaliGetParamsType_GetFunc` | `b4c4901e6572f911` |
| `DeviceFlycontrolGlassesSensorsCaliGlassesCompassGetStatus_GetFunc` | `cb290f6d4926cf06` |
| `DeviceFlycontrolGlassesSensorsCaliGlassesImuGetStatus_GetFunc` | `3a11328427afa7e5` |
| `DeviceFlycontrolGlassesSensorsCaliGlassesStartCompassCaliAck_GetFunc` | `ba91f1eb37ab6a47` |
| `DeviceFlycontrolGlassesSensorsCaliGlassesStartImuCaliAck_GetFunc` | `b767194f245c68c0` |
| `DeviceFlycontrolGlassesSensorsCaliSetParamsType_GetFunc` | `4ee5ad4366352134` |
| `DeviceFlycontrolGlassesSensorsCaliSetStartGlassesCompassCali_GetFunc` | `95365b87211098b5` |
| `DeviceFlycontrolGlassesSensorsCaliSetStartGlassesImuCali_GetFunc` | `0deb049a8e2bf7a3` |
| `DeviceFlycontrolGlassesSensorsCaliSetStopGlassesCompassCali_GetFunc` | `5625b20a6fa4d51f` |
| `DeviceFlycontrolGlassesSensorsCaliSetStopGlassesImuCali_GetFunc` | `302a9a3a9f36799a` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetFgRpmStateActive` | `0f2f7050edee2f8d` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetGetParamsType` | `65d23846f43e63af` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetGlassesCompassGetStatus` | `0bce243e622084cc` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetGlassesImuGetStatus` | `7b4971dc3fc20195` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetGlassesStartCompassCaliAck` | `4255b38a6aa5560b` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetGlassesStartImuCaliAck` | `6bfe8c4b27870f9e` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetSetParamsType` | `ef97b277cf64908f` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetSetStartGlassesCompassCali` | `944e45010eb92f37` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetSetStartGlassesImuCali` | `3e2e63587f25c941` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetSetStopGlassesCompassCali` | `3d8236091f9cff50` |
| `DeviceFlycontrolGlassesSensorsCali_OnGetSetStopGlassesImuCali` | `d706818126cc3241` |
| `DeviceFlycontrolGlassesSensorsGlassesCompassStatus_GetFunc` | `7edb54372c83fdac` |
| `DeviceFlycontrolGlassesSensorsGlassesImuCaliProgress_GetFunc` | `e66ea3fab67065d4` |
| `DeviceFlycontrolGlassesSensorsGlassesImuCaliState_GetFunc` | `e2bec2b588d789dd` |
| `DeviceFlycontrolGlassesSensorsGlassesImuImageIndex_GetFunc` | `3d074d4439921cdb` |
| `DeviceFlycontrolGlassesSensorsGlassesStopCompassCaliAck_GetFunc` | `c4133b4439db911a` |
| `DeviceFlycontrolGlassesSensors_OnGetGlassesCompassStatus` | `d1bc65e61511a0d6` |
| `DeviceFlycontrolGlassesSensors_OnGetGlassesImuCaliProgress` | `0a2f016ebb4cb920` |
| `DeviceFlycontrolGlassesSensors_OnGetGlassesImuCaliState` | `8823a61badec416b` |
| `DeviceFlycontrolGlassesSensors_OnGetGlassesImuImageIndex` | `72ab44023911e9b5` |
| `DeviceFlycontrolGlassesSensors_OnGetGlassesStopCompassCaliAck` | `8ac5d6cf9a5e0eff` |
| `DeviceFlycontrolOsdBatteryPush_OnGetIsDjiBattery` | `11163392bbfb2e28` |
| `DeviceFlycontrolOsdBatteryPush_OnSetIsDjiBattery` | `a71f66caed27bbd1` |
| `DeviceFlycontrolSensorsCaliGetParamsType_GetFunc` | `2c6b702b389c8216` |
| `DeviceFlycontrolSensorsCaliSetParamsType_GetFunc` | `2376fe46356394d5` |
| `DeviceFlycontrolSensorsCaliSetStartCompassCali_GetFunc` | `859cabd11a38e9b3` |
| `DeviceFlycontrolSensorsCaliSetStartImuCali_GetFunc` | `0898dd0b2fa0be7e` |
| `DeviceFlycontrolSensorsCaliSetStopCompassCali_GetFunc` | `6aefe275a3370e29` |
| `DeviceFlycontrolSensorsCali_OnGetGetParamsType` | `d28f9bf08db553d6` |
| `DeviceFlycontrolSensorsCali_OnGetSetParamsType` | `ec1b3366affb4fd0` |
| `DeviceFlycontrolSensorsCali_OnGetSetStartCompassCali` | `269eae43d855c43b` |
| `DeviceFlycontrolSensorsCali_OnGetSetStartImuCali` | `732af0b867ebc7a2` |
| `DeviceFlycontrolSensorsCali_OnGetSetStopCompassCali` | `474d16ec965c42d5` |
| `DeviceFlycontrolSensorsCompassCaliStage_GetFunc` | `54b6ccceb25b07ab` |
| `DeviceFlycontrolSensorsCompassStatus_GetFunc` | `ebb4c6894cb69a76` |
| `DeviceFlycontrolSensorsImuCaliProgress_GetFunc` | `461e992fec415066` |
| `DeviceFlycontrolSensorsImuCaliState_GetFunc` | `1bcc651190a038ee` |
| `DeviceFlycontrolSensorsImuStatus_GetFunc` | `1a7c7c56908a9956` |
| `DeviceFlycontrolSensorsStartCompassCaliAck_GetFunc` | `cb2898c053c8e166` |
| `DeviceFlycontrolSensorsStartImuCaliAck_GetFunc` | `db839012b8a4274a` |
| `DeviceFlycontrolSensorsStopCompassCaliAck_GetFunc` | `a39479c77bac45ad` |
| `DeviceFlycontrolSensorsUavIMUCurrentSide_GetFunc` | `d20506694b13fe90` |
| `DeviceFlycontrolSensorsUavIMURequrieSide_GetFunc` | `30f6e0386a221d46` |
| `DeviceFlycontrolSensors_OnGetCompassCaliStage` | `e6566aaf881b0278` |
| `DeviceFlycontrolSensors_OnGetCompassStatus` | `bd5fae6b7764cfd6` |
| `DeviceFlycontrolSensors_OnGetImuCaliProgress` | `d2a1d365f1da0d72` |
| `DeviceFlycontrolSensors_OnGetImuCaliState` | `a8c943cb993a93f0` |
| `DeviceFlycontrolSensors_OnGetImuStatus` | `d21e1724e8d6da1a` |
| `DeviceFlycontrolSensors_OnGetStartCompassCaliAck` | `aa61cc71827cf8a0` |
| `DeviceFlycontrolSensors_OnGetStartImuCaliAck` | `96f080d4d7909871` |
| `DeviceFlycontrolSensors_OnGetStopCompassCaliAck` | `40fefbbd55a3b305` |
| `DeviceFlycontrolSensors_OnGetUavIMUCurrentSide` | `58e038e5dbe54c3e` |
| `DeviceFlycontrolSensors_OnGetUavIMURequrieSide` | `f085014201693a34` |
| `DeviceGeoSenseDatabase_OnGetupgradeAck` | `f6719910a0dc6afc` |

The CSV files contain 1,210 more matches. Use the `hash` column to reproduce the selection.

## Searching

```sh
# Which releases contain adb_shell?
zcat findings/reversing/index/*.csv.gz | grep -i 'adb_shell'

# List subsystem symbols for a release
zcat findings/reversing/index/fw-1400zv902.csv.gz | grep ',dji_sec,' | cut -d, -f6 | sort -u | less

# Count symbol and hash pairs that occur nine times
zcat findings/reversing/index/*.csv.gz | awk -F, 'NR>1{print $5","$6}' | sort -u | cut -d, -f2 | sort | uniq -c | awk '$1==9'
```

## Related research

- [G3 root and comparison](../root-and-security/g3-root-and-comparison.md) — root paths, hook addresses, DUML behaviour on ZV902 vs ZV300
- [DUML and DUSS](../protocol/duml-and-duss.md) — command framing, address maps, gated service calls
- [SDR / analog](../../sdr/README.md) — radio control, RXDFE channels, FM-CVBS demodulator
- [Mods and UI](../mods-and-ui/) — display compositor, input mapping, on-device hooks
- [Firmware matrix](../firmware/zv300-firmware-matrix.md) — release list, hashes, what changed between OTAs

## Notes

- The matrix covers the 16 Tier-A binaries per version (root/upgrade/ADB/DUML/security surface). The full image contains 600+ ELFs; see the firmware matrix for what is extracted.
- The ZV900 row is the full extracted tree from the bench unit, all 148 programs decompiled end to end (117,761 functions, no per-program cap). It is not a Tier-A subset.
- Function bodies were decompiled, not executed; a matching hash means identical normalised decompiler output, which is strong but not cryptographic evidence of identical machine code.
- Addresses shift between releases. Use the hash to follow a routine, then read the per-version address from the CSV.
