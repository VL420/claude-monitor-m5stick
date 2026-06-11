#!/usr/bin/env python3
"""
Watcher — detecta o M5Stick e inicia push_serial.py automaticamente.
Roda em background via LaunchAgent. Reinicia o push se o cabo for
reconectado.
"""

import glob
import os
import subprocess
import sys
import time

PATTERN = "/dev/cu.usbserial-*"
SCRIPT  = os.path.join(os.path.dirname(os.path.abspath(__file__)), "push_serial.py")
PYTHON  = sys.executable


def find_port():
    ports = glob.glob(PATTERN)
    return ports[0] if ports else None


def log(msg):
    print(msg, flush=True)


if __name__ == "__main__":
    log("Watcher iniciado. Aguardando M5Stick...")
    while True:
        port = find_port()
        if port:
            log(f"M5Stick detectado em {port}. Iniciando push...")
            subprocess.run([PYTHON, SCRIPT, port])
            log("Push encerrado. Aguardando reconexao...")
            # Espera o device sumir de fato antes de tentar de novo
            while find_port():
                time.sleep(1)
        time.sleep(2)
