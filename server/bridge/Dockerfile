FROM python:3.12-slim
WORKDIR /app
COPY server/bridge/requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY server/bridge/auselia_bridge ./auselia_bridge
COPY config/columns.json /app/config/columns.json
ENV COLUMNS_FILE=/app/config/columns.json DATA_DIR=/data PYTHONUNBUFFERED=1
RUN mkdir -p /data && chown 1000:1000 /data
USER 1000:1000
CMD ["python", "-m", "auselia_bridge"]
