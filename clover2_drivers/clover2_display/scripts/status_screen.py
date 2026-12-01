#!/usr/bin/env python3
"""Startup status screen for the onboard display.

Shows hostname, CPU load, memory usage, SoC temperature and uptime.
Yields the display to any other publisher on the display image topic.
"""

import dataclasses
import socket
import threading
from pathlib import Path

import cv2
import numpy as np
import rclpy
from clover2_display import DisplayClient
from rclpy.executors import ExternalShutdownException, SingleThreadedExecutor
from rclpy.node import Node

PROC_STAT = Path("/proc/stat")
PROC_MEMINFO = Path("/proc/meminfo")
PROC_UPTIME = Path("/proc/uptime")
THERMAL_ZONE = Path("/sys/class/thermal")

FONT = cv2.FONT_HERSHEY_SIMPLEX
TITLE_SCALE = 0.45
ROW_SCALE = 0.4
TITLE_Y = 16
ROW_STEP = 11
ROW_TOP = TITLE_Y + ROW_STEP + 2

DEFAULT_UPDATE_PERIOD = 1.0
DEFAULT_WAIT_TIMEOUT = 30.0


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
    """Return CPU load in percent between two ``/proc/stat`` samples."""
    if not prev or not cur or len(prev) != len(cur):
        return 0.0

    deltas = [c - p for p, c in zip(prev, cur)]
    total = sum(deltas)
    if total <= 0:
        return 0.0

    idle = deltas[3] + (deltas[4] if len(deltas) > 4 else 0)
    return max(0.0, min(100.0, (1.0 - idle / total) * 100.0))


def mem_percent(path: Path = PROC_MEMINFO) -> float | None:
    """Return used memory in percent, or ``None`` if unavailable."""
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
    """Return SoC temperature in Celsius for the given thermal zone."""
    try:
        raw = (THERMAL_ZONE / f"thermal_zone{zone}" / "temp").read_text().strip()
        return int(raw) / 1000.0
    except (OSError, ValueError):
        return None


def uptime_sec(path: Path = PROC_UPTIME) -> int:
    """Return system uptime in seconds, or ``0`` if unavailable."""
    try:
        return int(float(path.read_text().split()[0]))
    except (OSError, ValueError, IndexError):
        return 0


def format_uptime(seconds: int) -> str:
    """Format uptime as ``H:MM:SS`` or ``Dd HH:MM`` when a day or more."""
    days, rem = divmod(max(seconds, 0), 86400)
    hours, rem = divmod(rem, 3600)
    minutes = rem // 60
    if days > 0:
        return f"{days}d {hours:02d}:{minutes:02d}"
    return f"{hours:02d}:{minutes:02d}:{rem % 60:02d}"


def fit_text(text: str, max_width: int, scale: float) -> str:
    """Truncate ``text`` with an ellipsis so it fits into ``max_width``."""
    if cv2.getTextSize(text, FONT, scale, 1)[0][0] <= max_width:
        return text

    tail = "..."
    while text and cv2.getTextSize(text + tail, FONT, scale, 1)[0][0] > max_width:
        text = text[:-1]
    return text + tail


@dataclasses.dataclass(frozen=True)
class StatusSample:
    """One reading of the system metrics shown on the status screen."""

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
    """Render a sample into a ``mono8`` canvas of the given size."""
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

    put(sample.hostname, TITLE_Y, TITLE_SCALE)
    for i, row in enumerate(sample.rows()):
        y = ROW_TOP + i * ROW_STEP
        if y >= height:
            break
        put(row, y, ROW_SCALE)

    return canvas


class StatusScreen(Node):
    """Node that periodically sends the status screen to the display driver."""

    def __init__(self) -> None:
        """Declare parameters and read the hostname."""
        super().__init__("status_screen")

        self.declare_parameter("update_period", DEFAULT_UPDATE_PERIOD)
        self.declare_parameter("wait_timeout", DEFAULT_WAIT_TIMEOUT)
        self.declare_parameter("thermal_zone", 0)

        self._period = float(self.get_parameter("update_period").value)
        if self._period <= 0.0:
            self.get_logger().warn(
                f"update_period must be > 0, using {DEFAULT_UPDATE_PERIOD}"
            )
            self._period = DEFAULT_UPDATE_PERIOD

        self._wait_timeout = float(self.get_parameter("wait_timeout").value)
        self._zone = int(self.get_parameter("thermal_zone").value)

        self._hostname = socket.gethostname()
        self._display: DisplayClient | None = None
        self._timer = None
        self._prev_cpu: list[int] | None = None
        self.finished = False

    def connect(self) -> None:
        """Wait for the display driver and start the update timer.

        Runs on a background thread so that waiting for the driver does not
        block the executor. Sets ``finished`` when the node should exit.
        """
        try:
            base = self.get_namespace().rstrip("/")
            display = DisplayClient(
                self, base_path=f"{base}/display", timeout=self._wait_timeout
            )

            if not display.valid:
                self.finished = True
                return

            self._prev_cpu = _read_cpu_times()

            self._display = display
            self._timer = self.create_timer(self._period, self._on_timer)
            self.get_logger().info(
                f"Status screen started: {display.width}x{display.height}, "
                f"period {self._period:.2f} s"
            )
        except Exception as e:
            self.get_logger().error(f"Status screen failed to start: {e}")
            self.finished = True

    def stop(self) -> None:
        """Ask the node to exit; safe to call from any thread."""
        self.finished = True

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
            self.get_logger().warn(
                "Another publisher detected on "
                f"'{self._display.image_topic}', stopping status screen"
            )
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
    """Run the status screen node until it yields or is shut down."""
    rclpy.init(args=args)
    executor = SingleThreadedExecutor()
    node = StatusScreen()
    executor.add_node(node)

    connect_thread = threading.Thread(target=node.connect, daemon=True)
    connect_thread.start()

    try:
        while not node.finished:
            executor.spin_once(timeout_sec=0.2)
    except (KeyboardInterrupt, ExternalShutdownException):
        pass
    finally:
        node.stop()
        connect_thread.join(timeout=2.0)
        executor.shutdown()
        rclpy.try_shutdown()


if __name__ == "__main__":
    main()
