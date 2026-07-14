# E-Paper Server Health Monitor

A pair of programs for monitoring server usage over the Internet with MQTT

## Features

- Display CPU Usage, RAM Usage, and core temperature on an e-paper display
- MQTT Quality of Service to only update e-paper screen when necessary
- MQTT Last Will messages and disconnect procedures to monitor server connection health
- ESP32 C and C++ with custom e-ink handler to display usage bars
- Python scripts for both the publisher and subscriber side for testing
- TLS support in progress

## Images

Auto-updating display of CPU, RAM, and Temperature
![Status Display](images/status.webp)


Display after receiving a disconnect message through LWT
![Disconnected Display](images/disconnected.webp)

## Building

### Building with Docker
I mount the directory and the usb device to a docker container loaded with esp-idf using:

```
podman run -it --rm -v $PWD:$PWD:z -v /dev:/dev --privileged --workdir $PWD espressif/idf:v6.0.2 /bin/bash
```

### Python Side

The server/publisher side is run with a venv that has `psutil` and `paho-mqtt` installed.

Set up the venv and install the requirements:
```
python -m venv venv
. ./venv/bin/activate
pip install -r requirements.txt
```

Then run the server with the venv active.
```
. ./venv/bin/activate
python publisher/publisher.py
```

