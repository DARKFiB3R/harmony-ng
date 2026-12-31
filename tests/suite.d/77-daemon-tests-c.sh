# hub_daemon_test on the mock root (3 of 3): MQTT, RF key channel, IR hold, Logitech shim, web UI checks
# (moved from tests/run_mock_suite.sh; the suite sources this file)

# bt_reconnect.sh in a host sandbox (a stale pid file never kills another process)
python3 "$SCRIPT_DIR/test_bt_reconnect_pidfile.py"
# init.sh: one hub_btstack per Bluetooth adapter, each with its own restart backoff
python3 "$SCRIPT_DIR/test_init_bt_instances.py"
python3 "$SCRIPT_DIR/test_mqtt_v2.py"
# MQTT over TLS (mqtt_tls.c, hub_fetch --tunnel), port 9761
python3 "$SCRIPT_DIR/test_mqtt_tls.py"
# commandRole: what commands from the broker may do, port 9762
python3 "$SCRIPT_DIR/test_mqtt_command_role.py"
python3 "$SCRIPT_DIR/test_hub_led_settings.py"
python3 "$SCRIPT_DIR/test_hub_led_scripts.py"
python3 "$SCRIPT_DIR/test_rf_key_channel.py"
# A held infrared key repeats until its release (real sends through the mock transmitter, timed)
python3 "$SCRIPT_DIR/test_ir_hold.py"
# hub_daemon: a key for a network or Bluetooth device passes an infrared code on air (real time)
python3 "$SCRIPT_DIR/test_live_key_passes_ir.py"
# GET /api/latency: a key's times from the key channel to the first frame on the mock bus
python3 "$SCRIPT_DIR/test_key_latency_api.py"
# An infrared press sends start + the device's pressMinRepeats repeat parts, as a stock Hub does
python3 "$SCRIPT_DIR/test_ir_press_frames.py"
# The held-key player sleeps while idle
python3 "$SCRIPT_DIR/test_ir_hold_idle_cpu.py"
python3 "$SCRIPT_DIR/test_cmd_actions.py"
python3 "$SCRIPT_DIR/test_rf_status_push.py"
python3 "$SCRIPT_DIR/test_boot_time.py"
python3 "$SCRIPT_DIR/test_hbus.py"
python3 "$SCRIPT_DIR/test_ssdp.py"
python3 "$SCRIPT_DIR/test_hbus_aioharmony.py"
python3 "$SCRIPT_DIR/test_save_json_types.py"
python3 "$SCRIPT_DIR/test_icon_proxy_limits.py"
python3 "$SCRIPT_DIR/test_device_delay_limits.py"


