#!/usr/bin/env python3

import dataclasses
import socket
import threading
from pathlib import Path

import cv2
import numpy as np
from clover2_display import DisplayClient
import rclpy
from rclpy.executors import ExternalShutdownException, SingleThreadedExecutor
from rclpy.node import Node

PROC_STAT = Path("/proc/stat")
PROC_MEMINFO = Path("/proc/meminfo")
PROC_UPTIME = Path("/proc/uptime")
THERMAL_ZONE = Path("/sys/class/thermal")

FONT = cv2.FONT_HERSHEY_SIMPLEX
TITLE_SCALE = 0.45
ROW_SCALE = 0.4
ROW_STEP = 11


def _read_cpu_times(path: Path = PROC_STAT) -> list[int] | None:
    try:
        with path.open() as f:
            first = f.readline()
    except OSError:
        return None

    parts = first.split()
    if len(parts) < 5 or parts[0] != "cpu":
        return None

    return [int(p) for p in parts[1:]]


def cpu_percent(prev: list[int] | None, cur: list[int] | None) -> float:
    if not prev or not cur or len(prev) != len(cur):
        return 0.0

    deltas = [c - p for p, c in zip(prev, cur)]
    total = sum(deltas)
    if total <= 0:
        return 0.0

    idle = deltas[3] + (deltas[4] if len(deltas) > 4 else 0)
    return max(0.0, min(100.0, (1.0 - idle / total) * 100.0))


def mem_percent(path: Path = PROC_MEMINFO) -> float | None:
    try:
        info: dict[str, int] = {}
        with path.open() as f:
            for line in f:
                key, value = line.split(":", 1)
                info[key] = int(value.split()[0])
    except (OSError, ValueError, IndexError):
        return None

    total = info.get("MemTotal", 0)
    if total <= 0:
        return None

    available = info.get("MemAvailable", total)
    return max(0.0, min(100.0, (total - available) / total * 100.0))


def cpu_temp_c(zone: int = 0) -> float | None:
    try:
        raw = (THERMAL_ZONE /
               f"thermal_zone{zone}" / "temp").read_text().strip()
        return int(raw) / 1000.0
    except (OSError, ValueError):
        return None


def uptime_sec(path: Path = PROC_UPTIME) -> int:
    try:
        return int(float(path.read_text().split()[0]))
    except (OSError, ValueError, IndexError):
        return 0


def format_uptime(seconds: int) -> str:
    days, rem = divmod(max(seconds, 0), 86400)
    hours, rem = divmod(rem, 3600)
    minutes = rem // 60
    if days > 0:
        return f"{days}d {hours:02d}:{minutes:02d}"
    return f"{hours:02d}:{minutes:02d}:{rem % 60:02d}"


def fit_text(text: str, max_width: int, scale: float) -> str:
    if cv2.getTextSize(text, FONT, scale, 1)[0][0] <= max_width:
        return text

    tail = "..."
    while text and cv2.getTextSize(text + tail, FONT, scale, 1)[0][0] > max_width:
        text = text[:-1]
    return text + tail


@dataclasses.dataclass(frozen=True)
class StatusSample:
    hostname: str
    cpu_percent: float
    mem_percent: float | None
    cpu_temp_c: float | None
    uptime_sec: int

    def rows(self) -> list[str]:
        mem = "--%" if self.mem_percent is None else f"{self.mem_percent:.0f}%"
        rows = [f"CPU {self.cpu_percent:.0f}%", f"MEM {mem}"]
        if self.cpu_temp_c is not None:
            rows.append(f"TMP {self.cpu_temp_c:.0f}C")
        rows.append(f"UP {format_uptime(self.uptime_sec)}")
        return rows


def render(sample: StatusSample, width: int, height: int) -> np.ndarray:
    canvas = np.zeros((height, width), dtype=np.uint8)

    def put(text: str, y: int, scale: float) -> None:
        cv2.putText(
            canvas,
            fit_text(text, width - 2, scale),
            (2, y),
            FONT,
            scale,
            255,
            1,
            cv2.LINE_8,
        )

    put(sample.hostname, 16, TITLE_SCALE)
    for i, row in enumerate(sample.rows()):
        put(row, 29 + i * ROW_STEP, ROW_SCALE)

    return canvas


class StatusScreen(Node):
    def __init__(self) -> None:
        super().__init__("status_screen")

        self.declare_parameter("thermal_zone", 0)
        self._zone = int(self.get_parameter("thermal_zone").value)

        self._hostname = socket.gethostname()
        self._display: DisplayClient | None = None
        self._timer = None
        self._prev_cpu: list[int] | None = None
        self.finished = False

    def connect(self) -> None:
        base = self.get_namespace().rstrip("/")
        self._display = DisplayClient(
            self, base_path=f"{base}/display", timeout=30.0
        )

        if not self._display.valid:
            self.finished = True
            return

        period = 0.5
        self._timer = self.create_timer(period, self._on_timer)
        self.get_logger().info(
            f"Status screen started: {self._display.width}x{self._display.height}, "
            f"period {period:.2f} s"
        )

    def _collect(self) -> StatusSample:
        current = _read_cpu_times()
        sample = StatusSample(
            hostname=self._hostname,
            cpu_percent=cpu_percent(self._prev_cpu, current),
            mem_percent=mem_percent(),
            cpu_temp_c=cpu_temp_c(self._zone),
            uptime_sec=uptime_sec(),
        )

        self._prev_cpu = current
        return sample

    def _on_timer(self) -> None:
        if self._display is None:
            return

        if self.count_publishers(self._display.image_topic) > 1:
            self.destroy_timer(self._timer)
            self._timer = None
            self.finished = True
            return

        sample = self._collect()
        self._display.send_cv_image(
            render(sample, self._display.width, self._display.height),
            encoding="mono8",
        )


def main(args=None) -> None:
    rclpy.init(args=args)
    executor = SingleThreadedExecutor()

    try:
        node = StatusScreen()
        executor.add_node(node)

        threading.Thread(target=node.connect, daemon=True).start()
        while not node.finished:
            executor.spin_once(timeout_sec=0.2)
    except (KeyboardInterrupt, ExternalShutdownException):
        pass
    finally:
        executor.shutdown()
        rclpy.shutdown()


if __name__ == "__main__":
    main()
