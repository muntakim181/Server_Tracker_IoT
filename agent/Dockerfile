# Debian slim (glibc) so the NVIDIA container toolkit's nvidia-smi can run inside
# the container. See docker-compose.gpu.yml.
FROM python:3.12-slim

LABEL org.opencontainers.image.title="server-tracker-agent" \
      org.opencontainers.image.description="Resource and Docker status agent for the ESP32 Server Tracker"

COPY server_tracker_agent.py /app/server_tracker_agent.py

ENV PYTHONDONTWRITEBYTECODE=1 \
    AGENT_PORT=9876

EXPOSE 9876

HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
  CMD python -c "import os,urllib.request; urllib.request.urlopen('http://127.0.0.1:%s/health' % os.environ.get('AGENT_PORT','9876'), timeout=4)" || exit 1

CMD ["python", "-u", "/app/server_tracker_agent.py"]
