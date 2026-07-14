# Getting CPU temp
# iterate through /sys/class/hwmon/ until you find one where the contents of 'name' are 'coretemp'
# then read the value of of the first valid temp*_input, and divide by 1000.0f to get celsius

# Getting CPU usage %
# idk

# Connect to mqtt
# run polling loop every 1 second that gets data, checks for diffs, and then sends just the diffs
# Set up Last Will to send disconnect error

import psutil
import paho.mqtt.client as mqtt
import threading
import time # time.sleep
import struct # struct.pack
from dataclasses import dataclass
import signal

@dataclass
class DeviceStatus:
    cpu_percent: float
    ram_percent: float
    temperature: float

MQTT_SERVER = "buzzy.servers.yasper.me"
MQTT_TOPIC = "healthmon/buzzy"

# Packet types
PACKTYPE_STATUS = 0x01
PACKTYPE_ERROR = 0x02

should_quit = True

def serialize(status: DeviceStatus):
    return struct.pack(">Bfff", PACKTYPE_STATUS, status.cpu_percent, status.ram_percent, status.temperature)

def update_loop(client):
    global should_quit

    last_status = None
    status = DeviceStatus(0,0,0)


    while should_quit:
        time.sleep(0.5) # Wait until start

    print("Starting update loop")

    while not should_quit:
        last_status = status
        status = DeviceStatus(0,0,0)
        status.cpu_percent = psutil.cpu_percent()
        status.ram_percent = psutil.virtual_memory().percent

        temps = psutil.sensors_temperatures()['coretemp']
        status.temperature = sum(x.current for x in temps) / len(temps)

        if (abs(status.cpu_percent - last_status.cpu_percent) > 2 or
            abs(status.ram_percent - last_status.ram_percent) > 2 or
            abs(status.temperature - last_status.temperature) > 2):
            client.publish(MQTT_TOPIC, serialize(status), qos=1)
            print("Published status with qos=1")

        time.sleep(1)

    client.publish(MQTT_TOPIC, b'\x02Disconnected', qos=1)


def on_connect(client, userdata, flags, reason_code, props):
    global should_quit

    print(f"Connected with result code {reason_code}")
    client.publish(MQTT_TOPIC, "Connected", qos=2)

    client.will_set(MQTT_TOPIC, b'\x02Failed', qos=1)
    should_quit = False

def on_message(client, userdata, message):
    pass

def on_log(client, userdata, paho_log_level, message):
    if paho_log_level != mqtt.LogLevel.MQTT_LOG_DEBUG:
        print(message)

def sigint_handler(sig, frame):
    global should_quit
    should_quit = True
    print("Ctrl-C pressed")

def main():
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    client.on_connect = on_connect
    client.on_message = on_message

    signal.signal(signal.SIGINT, sigint_handler)

    client.enable_logger()
    client.on_log = on_log
    client.connect(MQTT_SERVER, 1883, 60)

    client.loop_start()
    print("Loop started")

    update_loop(client)

    client.loop_stop()
    client.disconnect()

if __name__ == "__main__":
    main()
