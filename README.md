# E-Paper Server Health Monitor

### Building with Docker
I mount the directory and the usb device to a docker container loaded with esp-idf using:

```
podman run -it --rm -v $PWD:$PWD:z -v /dev:/dev --privileged --workdir $PWD espressif/idf:v6.0.2 /bin/bash
```

### Python Side

The server is run with the venv that has `psutil` and `paho-mqtt` installed.

```
. ./venv/bin/activate
python publisher.py
```

