FROM espressif/idf:v5.3

WORKDIR /app

COPY . /app

SHELL ["/bin/bash", "-c"]
RUN . /opt/esp/idf/export.sh && \
    python3 rg_tool.py --target=astro-go build-img
