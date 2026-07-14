import struct # struct.pack
from dataclasses import dataclass
import paho.mqtt.client as mqtt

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

def on_connect(client, userdata, flags, reason_code, props):
    print(f"Connected with result code {reason_code}")
    client.subscribe(MQTT_TOPIC)

def on_message(client, userdata, message):
    if message.payload[0] == PACKTYPE_STATUS:
        data = struct.unpack(">Bfff", message.payload)
        status = DeviceStatus(data[1], data[2], data[3])
        print(status)
    elif message.payload[0] == PACKTYPE_ERROR:
        print("Got LWT message")
        print(message.payload[1:])
    else:
        print("Unrecognized message")
        print(str(message.payload))

def main():
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(MQTT_SERVER, 1883, 60)

    client.loop_forever()

if __name__ == "__main__":
    main()
