"""Control panel for the effect program. It builds itself from the effect program's own
description of its effects, and lets you switch effects on and off while it runs.

When it starts, the panel asks the effect program (C) to describe its effects by
sending "!describe" over UDP. The effect program replies with one description per
effect: its name, colour, whether it is switched on, and its controls, with their
current values. The panel shows the switched-on effects, each as an outline
around its controls, with the effect's name on the top left in its colour. It
sends each control's value to the effect as a line of text:

    "gain 0.500"        (values are normalized, 0.0 to 1.0)

A message is sent whenever a control changes, and every value is re-sent once a
second so a receiver that starts later still picks up the current settings.

The effect replies on the same socket, in the same form, with the value each
control's setter actually applied, in real units:

    "trm_rate 1.57"     (shown under the percentage as "1.57 Hz")

Only controls with "units" get this value line.

The bar along the top
    Effects     a menu with a tick box for every effect. Ticking one asks the
                effect program to switch it on ("!effect on <name>"), unticking
                asks for it to be switched off. The tick shows what the effect
                program has confirmed ("!active 1 <name>"), and the request is
                repeated until it does. If nothing is confirmed within a few
                seconds (the audio isn't running, say), the tick goes back.
                The menu stays open, so several effects can be switched in one
                go: click outside it, or press Esc, to close it.
    Regenerate  rebuilds the panel to show the effects that are switched on.
                Until then, an effect that was switched off is greyed out, and
                one that was switched on isn't shown yet. The button is
                highlighted whenever the panel is out of date.

Until the effect program replies, the panel keeps asking, so you can start the
panel and the effect program in either order.

Runs on Windows, macOS and Linux.
Requires: PySide6 (pip install PySide6)
Run:      python control_panel.py [--host 127.0.0.1] [--port 9001]
          (on macOS and Linux the command is usually python3)
"""
import argparse
import json
import math
import socket
import sys
import time

from PySide6.QtCore import QSize, QSocketNotifier, Qt, QTimer, Signal
from PySide6.QtGui import QColor
from PySide6.QtWidgets import (QApplication, QDial, QFrame, QGridLayout,
                               QGroupBox, QHBoxLayout, QLabel, QMenu,
                               QPushButton, QScrollArea, QSizePolicy,
                               QToolButton, QVBoxLayout, QWidget)


# ---------------------------------------------------------------------------
# Showing real values
# ---------------------------------------------------------------------------
# Units that read better scaled up by 1000 ("1.2 kHz" rather than "1200 Hz").
SCALED_UNITS = {"Hz": "kHz", "ms": "s"}


def format_value(value, units, trim=False):
    """Turn a value from the effect into text like "1.57 Hz" or "-6.0 dB".
    Uses fewer decimals as the number gets bigger, so the text stays short.
    With trim=True, zeros after the decimal point are dropped ("7", not "7.00")."""
    if not math.isfinite(value):
        return "--"
    if units in SCALED_UNITS and abs(value) >= 1000:
        value /= 1000
        units = SCALED_UNITS[units]
    size = abs(value)
    decimals = 0 if size >= 100 else 1 if size >= 10 else 2
    number = f"{value:.{decimals}f}"
    if trim and "." in number:
        number = number.rstrip("0").rstrip(".")
    return f"{number} {units}".strip()


class ValueLine(QLabel):
    """The grey line under a control that shows its value in real units.
    Shows "--" until the effect reports a value."""

    def __init__(self, units, trim=False):
        super().__init__()
        self.units = units
        self.trim = trim
        self.setAlignment(Qt.AlignCenter)
        self.setStyleSheet("color: gray;")
        self.setText("--")

    def show_value(self, value):
        self.setText(format_value(value, self.units, self.trim))


# ---------------------------------------------------------------------------
# Knob sizes. Knobs start at their full size, and shrink (down to the smallest
# size) when the window is too short for the screen. Below that, the panel
# scrolls instead.
# ---------------------------------------------------------------------------
DIAL_SIZE = 120             # a knob's full size, in pixels
DIAL_SMALLEST = 50          # the smallest a knob shrinks to before the panel scrolls

# The padding around each control, and inside each outline, in pixels
# (left, top, right, bottom). Qt's default is 11 on every side, which adds up
# to more height than the knobs themselves on a panel with many rows.
CONTROL_MARGINS = (4, 2, 4, 2)
GROUP_MARGINS = (8, 4, 8, 6)
CONTROL_SPACING = 2         # the gap between a control's title, dial and readouts


class Dial(QDial):
    """A QDial that asks for DIAL_SIZE, but can be squeezed down to
    DIAL_SMALLEST when there isn't room."""

    def __init__(self):
        super().__init__()
        self.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Expanding)

    def sizeHint(self):
        return QSize(DIAL_SIZE, DIAL_SIZE)

    def minimumSizeHint(self):
        return QSize(DIAL_SMALLEST, DIAL_SMALLEST)


# ---------------------------------------------------------------------------
# Widgets. Each takes (label, initial value, units, positions) and has a
# valueChanged signal that carries a number from 0.0 to 1.0, a value() method,
# and a set_display(value) method for the real value the effect reports.
# Only the rotary uses positions; the others accept it and ignore it.
# ---------------------------------------------------------------------------
class Knob(QWidget):
    """A labelled dial with a percentage readout, and below it the real value
    (if the control has units). Value is normalized 0.0-1.0."""

    valueChanged = Signal(float)
    trim_value = False      # show the real value as "7.00" (False) or "7" (True)

    def __init__(self, title, initial=0.5, units=None, positions=None, steps=100):
        super().__init__()
        # The dial moves in whole steps from 0 to self.steps. A knob has 100,
        # which is fine enough to feel smooth.
        self.steps = steps
        self.dial = Dial()
        self.dial.setRange(0, steps)
        self.dial.setPageStep(max(1, steps // 10))      # how far a click beside the handle moves it
        self.dial.setValue(round(initial * steps))
        self.dial.setNotchesVisible(True)

        self.title = QLabel(title)
        self.title.setAlignment(Qt.AlignCenter)
        self.title.setStyleSheet("font-weight: bold; font-size: 16px;")
        self.readout = QLabel()
        self.readout.setAlignment(Qt.AlignCenter)

        self.display = ValueLine(units, self.trim_value) if units is not None else None

        layout = QVBoxLayout(self)
        layout.setContentsMargins(*CONTROL_MARGINS)
        layout.setSpacing(CONTROL_SPACING)
        layout.addWidget(self.title)
        layout.addWidget(self.dial)
        layout.addWidget(self.readout)
        if self.display is not None:
            layout.addWidget(self.display)

        self.dial.valueChanged.connect(self._on_dial)
        self._on_dial(self.dial.value())

    def value(self):
        return self.dial.value() / self.steps

    def set_display(self, value):
        if self.display is not None:
            self.display.show_value(value)

    def readout_text(self, step):
        """The text under the dial when it is on the given step."""
        return f"{step}%"

    def _on_dial(self, step):
        self.readout.setText(self.readout_text(step))
        self.valueChanged.emit(step / self.steps)


class Rotary(Knob):
    """A dial that clicks between a fixed number of positions, like a rotary
    switch. The readout shows the position ("7 of 12"). The value it sends is
    still 0.0-1.0: the positions are spread evenly, so with 12 positions the
    first sends 0.0, the second 1/11, and the last 1.0."""

    trim_value = True

    def __init__(self, title, initial=0.0, units=None, positions=2):
        # One dial step per position, so the dial can only rest on a position.
        super().__init__(title, initial, units, steps=positions - 1)

    def readout_text(self, step):
        return f"{step + 1} of {self.steps + 1}"


class Switch(QWidget):
    """A labelled on/off button. Its value is 0.0 (off) or 1.0 (on)."""

    valueChanged = Signal(float)

    def __init__(self, title, initial=0.0, units=None, positions=None):
        super().__init__()
        self.display = ValueLine(units) if units is not None else None
        self.title = QLabel(title)
        self.title.setAlignment(Qt.AlignCenter)
        self.title.setStyleSheet("font-weight: bold; font-size: 16px;")

        self.button = QPushButton()
        self.button.setCheckable(True)
        self.button.setChecked(initial >= 0.5)
        self.button.setMinimumSize(90, 40)

        # The stretches above and below keep the switch vertically centred
        # when it sits in a row next to taller knobs.
        layout = QVBoxLayout(self)
        layout.setContentsMargins(*CONTROL_MARGINS)
        layout.setSpacing(CONTROL_SPACING)
        layout.addStretch()
        layout.addWidget(self.title)
        layout.addWidget(self.button, alignment=Qt.AlignCenter)
        if self.display is not None:
            layout.addWidget(self.display)
        layout.addStretch()

        self.button.toggled.connect(self._on_toggled)
        self._update_text()

    def value(self):
        return 1.0 if self.button.isChecked() else 0.0

    def set_display(self, value):
        if self.display is not None:
            self.display.show_value(value)

    def _update_text(self):
        self.button.setText("ON" if self.button.isChecked() else "OFF")

    def _on_toggled(self, _checked):
        self._update_text()
        self.valueChanged.emit(self.value())


# The control types the panel knows how to draw. The "type" in a description
# picks the widget from this table. To support a new kind of control, write a
# widget class like the ones above and add it here.
WIDGETS = {"knob": Knob, "switch": Switch, "rotary": Rotary}


# ---------------------------------------------------------------------------
# Control sets. Each effect's controls sit inside one outline, with the
# effect's name on the top left. The outline and the name share one colour.
# ---------------------------------------------------------------------------
DEFAULT_GROUP_COLOR = "gray"        # used when a set has no colour, or one Qt doesn't know
SWITCHED_OFF_COLOR = "#a0a0a0"      # the outline and name of an effect that has been switched off


class ControlGroup(QGroupBox):
    """A box around one set of controls. Inside, the controls are laid out in
    rows. With outlined=False it draws nothing, and just holds the controls.

    set_switched_on(False) greys the box and its controls out, and adds
    "(off)" to its name, for an effect that has been switched off since the
    panel was last built."""

    def __init__(self, label="", color=DEFAULT_GROUP_COLOR, outlined=True):
        super().__init__(label if outlined else "")
        self.label = label
        if outlined:
            # "QGroupBox::title" is the label. Putting it in the top margin
            # makes it sit on the outline, which breaks around the text.
            self.setStyleSheet(f"""
                QGroupBox {{
                    border: 2px solid {color};
                    border-radius: 8px;
                    margin-top: 10px;
                    padding-top: 8px;
                    font-size: 14px;
                    font-weight: bold;
                }}
                QGroupBox::title {{
                    subcontrol-origin: margin;
                    subcontrol-position: top left;
                    left: 12px;
                    padding: 0 6px;
                    color: {color};
                }}
                QGroupBox:disabled {{
                    border-color: {SWITCHED_OFF_COLOR};
                }}
                QGroupBox::title:disabled {{
                    color: {SWITCHED_OFF_COLOR};
                }}
            """)
        else:
            self.setStyleSheet("QGroupBox { border: none; }")
        self.rows = {}                  # row number -> the QHBoxLayout for that row

    def set_switched_on(self, on):
        self.setEnabled(on)
        self.setTitle(self.label if on else f"{self.label}  (off)")

    def row(self, number):
        """The layout for one row of this set, made the first time it's asked for."""
        return self.rows.setdefault(number, QHBoxLayout())

    def finish(self):
        """Call once every control is added. Stacks the rows top to bottom, in
        row-number order."""
        layout = QVBoxLayout(self)
        layout.setContentsMargins(*GROUP_MARGINS)
        layout.setSpacing(CONTROL_SPACING)
        for number in sorted(self.rows):
            layout.addLayout(self.rows[number])

    def first_row(self):
        return min(self.rows)

    def last_row(self):
        return max(self.rows)

    def widest_row(self):
        """How many controls the fullest row holds. Used to share out the width
        of the window, so a set with three knobs gets three times the room of a
        set with one."""
        return max(row.count() for row in self.rows.values())


# ---------------------------------------------------------------------------
# Laying out the sets
# ---------------------------------------------------------------------------
def arrange(boxes):
    """Work out where every box goes on the panel.

    The panel is a grid. Each row of controls is one grid row, and each control
    is one grid column wide. A box with controls on rows 0 and 1 is two grid
    rows tall, so one-row boxes can sit beside it on row 0 AND on row 1.

    Returns a list of slots. A slot is a rectangle of grid cells, and the boxes
    that sit side by side inside it (usually one). It is a dict with "boxes",
    and "top", "bottom", "left", "right". Bottom and right are one past the
    last cell, so the slot covers rows top..bottom-1 and columns left..right-1.
    """
    # Number the rows that are in use 0, 1, 2... so a gap in the row numbers
    # (rows 0, 1 and 5, say) doesn't leave an empty band on the panel.
    numbers = sorted({number for box in boxes for number in box.rows})
    grid_row = {number: i for i, number in enumerate(numbers)}

    taken = set()                       # every (row, column) cell that is in use

    def is_free(rows, columns):
        return not any((r, c) in taken for r in rows for c in columns)

    def take(rows, columns):
        taken.update((r, c) for r in rows for c in columns)

    # Step 1. In the order the effects were registered, each box takes the
    # leftmost spot that is free on all of its rows.
    slots = []
    for box in boxes:
        top = grid_row[box.first_row()]
        bottom = grid_row[box.last_row()] + 1
        width = box.widest_row()
        left = 0
        while not is_free(range(top, bottom), range(left, left + width)):
            left += 1
        right = left + width
        take(range(top, bottom), range(left, right))

        # One-row boxes that end up next to each other share a slot, so they
        # can share out any spare width between them.
        one_row = bottom - top == 1
        for slot in slots:
            if (one_row and slot["top"] == top and slot["bottom"] == bottom
                    and slot["right"] == left):
                slot["boxes"].append(box)
                slot["right"] = right
                break
        else:
            slots.append({"boxes": [box], "top": top, "bottom": bottom,
                          "left": left, "right": right})

    # Step 2. Fill the gaps. Each slot grows to the right for as long as the
    # cells beside it are empty, then downwards and upwards for as long as the
    # cells below and above it are empty. Rightmost slots go first, so they
    # reach the edge.
    width = max(slot["right"] for slot in slots)
    height = len(numbers)
    for slot in sorted(slots, key=lambda s: s["left"], reverse=True):
        rows = range(slot["top"], slot["bottom"])
        while slot["right"] < width and is_free(rows, [slot["right"]]):
            take(rows, [slot["right"]])
            slot["right"] += 1
    for slot in slots:
        columns = range(slot["left"], slot["right"])
        while slot["bottom"] < height and is_free([slot["bottom"]], columns):
            take([slot["bottom"]], columns)
            slot["bottom"] += 1
        while slot["top"] > 0 and is_free([slot["top"] - 1], columns):
            take([slot["top"] - 1], columns)
            slot["top"] -= 1
    return slots


# ---------------------------------------------------------------------------
# Reading the effect program's descriptions
# ---------------------------------------------------------------------------
def clean_color(text):
    """Turn a colour from a description into the form "#rrggbb". Accepts
    anything Qt understands: "#d98c2b", "#f80", or a name like "orange" or
    "steelblue". A missing or unknown colour becomes the default."""
    if text is not None:
        color = QColor(str(text))
        if color.isValid():
            return color.name()
        print(f"Unknown colour {text!r}, using {DEFAULT_GROUP_COLOR}", file=sys.stderr)
    return QColor(DEFAULT_GROUP_COLOR).name()


def clean_spec(spec):
    """Check one control from a description. Returns a tidy dict with any
    missing fields filled in, or None (with a message) if it is unusable."""
    try:
        name = str(spec["name"])
        kind = spec.get("type", "knob")
        if kind not in WIDGETS:
            raise ValueError(f"unknown control type {kind!r}")
        # None (or missing) means no value line; "" means a number with no units.
        units = spec.get("units")
        # Only a rotary has positions, and it needs at least two.
        positions = None
        if kind == "rotary":
            positions = int(spec["positions"])
            if positions < 2:
                raise ValueError(f"a rotary needs at least 2 positions, not {positions}")
        default = min(1.0, max(0.0, float(spec.get("default", 0.5))))
        return {
            "positions": positions,
            "units": None if units is None else str(units),
            "name": name,
            "label": str(spec.get("label", name)),
            "type": kind,
            "row": int(spec.get("row", 0)),
            "default": default,
            # Where the control is now, in the effect program. The panel starts
            # its widget there, so building the panel never moves a control.
            "value": min(1.0, max(0.0, float(spec.get("value", default)))),
        }
    except (KeyError, TypeError, ValueError, AttributeError) as e:
        print(f"Skipping control {spec!r}: {e!r}", file=sys.stderr)
        return None


def clean_effect(data):
    """Read one effect's description (the bytes of one datagram). Returns a tidy
    dict, or None if it isn't a usable description:
        name, color, active  the effect's name, colour, and whether it is on
        number, total        which description this is, and how many there are
        session              which run of the effect program it came from
        controls             its controls, as tidy dicts (see clean_spec)"""
    try:
        raw = json.loads(data.decode("utf-8"))
        number, total = int(raw["effect"]), int(raw["effects"])
        if not 0 <= number < total:
            return None
        controls = [s for s in (clean_spec(c) for c in raw.get("controls", [])) if s is not None]
        return {
            "name": str(raw["name"]),
            "color": clean_color(raw.get("colour", raw.get("color"))),
            "active": bool(raw.get("active", False)),
            "number": number,
            "total": total,
            "session": raw.get("session"),
            "controls": controls,
        }
    except (UnicodeDecodeError, ValueError, KeyError, TypeError, AttributeError):
        return None


# ---------------------------------------------------------------------------
# The Effects menu
# ---------------------------------------------------------------------------
class StayOpenMenu(QMenu):
    """A menu that stays open when one of its tick boxes is clicked, so several
    effects can be switched in one go. Clicking outside it, or Esc, closes it."""

    def mouseReleaseEvent(self, event):
        action = self.activeAction()
        if action is not None and action.isEnabled() and action.isCheckable():
            action.trigger()            # ticks or unticks it, without closing the menu
            return
        super().mouseReleaseEvent(event)

    def keyPressEvent(self, event):
        action = self.activeAction()
        if (event.key() in (Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space)
                and action is not None and action.isEnabled() and action.isCheckable()):
            action.trigger()
            return
        super().keyPressEvent(event)


# ---------------------------------------------------------------------------
# The panel
# ---------------------------------------------------------------------------
# What the panel sends to ask for the effects' descriptions, and how often it
# asks until it has them all.
DESCRIBE_REQUEST = b"!describe"
DESCRIBE_RETRY_MS = 500
# The biggest datagram UDP can carry, so any description fits.
MAX_DATAGRAM = 65535
# A request to switch an effect is repeated this often until the effect program
# confirms it, and given up after REQUEST_TIMEOUT_S.
REQUEST_RESEND_MS = 500
REQUEST_TIMEOUT_S = 3.0
# The effect program reports every effect's state once a second. If nothing at
# all has arrived for this long, it is shown as not connected.
NO_CONNECTION_S = 3.0
# How long a message about a request that wasn't confirmed stays in the status line.
NOTICE_S = 10.0
# The Regenerate button's look while the panel is out of date.
STALE_BUTTON_STYLE = "QPushButton { font-weight: bold; color: #1e6fd9; }"


class ControlPanel(QWidget):
    def __init__(self, host, port):
        super().__init__()
        self.setWindowTitle("Control Panel")
        self.addr = (host, port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        # Bind to any free port now, so we can receive replies before the first
        # send (on Windows, recvfrom on an unbound socket is an error).
        # When the effect is on this computer, bind to the loopback address
        # only. Binding to every network interface can make the macOS and
        # Windows firewalls ask whether Python may accept connections.
        local = host in ("127.0.0.1", "localhost")
        self.sock.bind(("127.0.0.1" if local else "", 0))
        self.sock.setblocking(False)
        # On Windows, sending to an effect that isn't running makes the next
        # recvfrom fail with "connection reset". Turn that off. macOS and Linux
        # don't do this, and don't have the setting.
        if hasattr(socket, "SIO_UDP_CONNRESET"):
            self.sock.ioctl(socket.SIO_UDP_CONNRESET, False)
        # Qt calls receive() whenever a reply is waiting, so nothing blocks the UI.
        self.notifier = QSocketNotifier(self.sock.fileno(), QSocketNotifier.Read, self)
        self.notifier.activated.connect(self.receive)

        # -- what the effect program has told us --
        self.effects = []               # every effect's description, in the effect program's order
        self.active = {}                # effect name -> whether the effect program says it is on
        self.incoming = {}              # descriptions arriving: number -> description
        self.incoming_session = None    # the run of the effect program they come from
        self.want_description = True    # True while asking for the descriptions
        self.last_heard = None          # when anything last arrived (time.monotonic), or None

        # -- what the panel is showing --
        self.controls = {}              # every control on the panel, by name. send_all() loops over it
        self.boxes = {}                 # effect name -> its ControlGroup, for the effects on the panel
        self.shown = set()              # the names of the effects the panel was built with
        self.actions = {}               # effect name -> its tick box in the Effects menu

        # -- requests to switch effects, waiting for the effect program to confirm them --
        self.pending = {}               # effect name -> (True for on / False for off, when to give up)
        self.notice = None              # (text, when it was set): a message for the status line

        # The bar along the top: the Effects menu and the Regenerate button.
        self.effects_menu = StayOpenMenu(self)
        self.effects_button = QToolButton()
        self.effects_button.setText("Effects")
        self.effects_button.setMenu(self.effects_menu)
        self.effects_button.setPopupMode(QToolButton.InstantPopup)
        self.effects_button.setEnabled(False)           # until the effects are known
        self.regenerate_button = QPushButton("Regenerate")
        self.regenerate_button.setToolTip("Rebuild the panel to show the effects that are switched on")
        self.regenerate_button.clicked.connect(self.regenerate)
        self.regenerate_button.setEnabled(False)
        top_bar = QHBoxLayout()
        top_bar.addWidget(self.effects_button)
        top_bar.addWidget(self.regenerate_button)
        top_bar.addStretch()

        self.status = QLabel()
        self.status.setAlignment(Qt.AlignCenter)
        self.status.setStyleSheet("color: gray;")

        # The sets of controls go into a grid, which sits inside a scroll area.
        # The window is sized to fit the screen (see fit_to_screen), and the
        # knobs shrink to fit it. Only if they would have to shrink below
        # DIAL_SMALLEST does a scroll bar appear. Each rebuild makes a new grid.
        self.scroll = QScrollArea()
        self.scroll.setWidgetResizable(True)        # the grid follows the window's size
        self.scroll.setFrameShape(QFrame.NoFrame)
        self.new_grid()

        layout = QVBoxLayout(self)
        layout.addLayout(top_bar)
        layout.addWidget(self.scroll)
        layout.addWidget(self.status)

        # Re-send every value once a second (UDP has no delivery guarantee, and
        # the receiver may be started after this panel). Started by build().
        self.heartbeat = QTimer(self)
        self.heartbeat.timeout.connect(self.send_all)

        # Ask for the descriptions until they have all arrived.
        self.describe_timer = QTimer(self)
        self.describe_timer.timeout.connect(self.request_description)
        self.describe_timer.start(DESCRIBE_RETRY_MS)

        # Repeat (or give up on) requests to switch effects, and keep the status
        # line up to date.
        self.request_timer = QTimer(self)
        self.request_timer.timeout.connect(self.check_requests)
        self.request_timer.start(REQUEST_RESEND_MS)

        self.request_description()
        self.update_status()

    # -- talking to the effect program -------------------------------------
    def sendto(self, data):
        try:
            self.sock.sendto(data, self.addr)
        except OSError:
            pass  # nothing to do if the send fails; the next one retries

    def send(self, name, value):
        self.sendto(f"{name} {value:.3f}".encode("ascii"))

    def send_all(self):
        for name, widget in self.controls.items():
            self.send(name, widget.value())

    def request_description(self):
        if self.want_description:
            self.sendto(DESCRIBE_REQUEST)

    def receive(self):
        """Read every waiting message from the effect program:
            {...}                one effect's description
            "!active 1 <name>"   an effect's state
            "<name> <value>"     a control's applied value, shown under it
        Anything malformed or unknown is ignored."""
        while True:
            try:
                data, _sender = self.sock.recvfrom(MAX_DATAGRAM)
            except (BlockingIOError, InterruptedError):
                return                  # nothing more waiting
            except OSError:
                return                  # e.g. a reset on Windows; the next message will come through
            self.last_heard = time.monotonic()
            if data.startswith(b"{"):
                self.on_description(data)
            elif data.startswith(b"!active "):
                try:
                    _word, state, name = data.decode("utf-8").split(" ", 2)
                    self.on_active(name, state == "1")
                except (UnicodeDecodeError, ValueError):
                    pass
            else:
                try:
                    name, text = data.decode("ascii").split()
                    value = float(text)
                except (UnicodeDecodeError, ValueError):
                    continue
                widget = self.controls.get(name)
                if widget is not None:
                    widget.set_display(value)

    # -- descriptions --------------------------------------------------------
    def on_description(self, data):
        """Collect the effects' descriptions as they arrive. Once there is one
        for every effect, all from the same run of the effect program, use them."""
        if not self.want_description:
            return                      # a late copy of descriptions we already have
        effect = clean_effect(data)
        if effect is None:
            print("Ignoring an unreadable description from the effect program", file=sys.stderr)
            return
        if effect["session"] != self.incoming_session:
            # From a different run of the effect program (it was restarted): start again.
            self.incoming = {}
            self.incoming_session = effect["session"]
        self.incoming[effect["number"]] = effect
        if len(self.incoming) < effect["total"]:
            return                      # more to come

        self.want_description = False
        self.effects = [self.incoming[n] for n in range(effect["total"])]
        self.incoming = {}
        for e in self.effects:
            self.active[e["name"]] = e["active"]
        self.build_menu()
        self.build()

    def regenerate(self):
        """Ask for the descriptions again. When they have all arrived, the panel
        is rebuilt with the effects that are switched on, with every control
        where it is now."""
        self.want_description = True
        self.incoming = {}
        self.request_description()
        self.update_status()

    # -- the Effects menu ----------------------------------------------------
    def build_menu(self):
        self.effects_menu.clear()
        self.actions = {}
        for e in self.effects:
            action = self.effects_menu.addAction(e["name"])
            action.setCheckable(True)
            if not e["controls"]:
                action.setToolTip("This effect has no controls to show")
            # "triggered" only comes from the user, never from setChecked(), so
            # showing a confirmed state can't send a request by mistake.
            action.triggered.connect(lambda on, n=e["name"]: self.request_effect(n, on))
            self.actions[e["name"]] = action
            self.show_effect_state(e["name"])
        self.effects_button.setEnabled(bool(self.effects))
        self.regenerate_button.setEnabled(True)

    def show_effect_state(self, name):
        """Make an effect's tick box match what is known about it: ticked if it
        is on, or if it has been asked to switch on and that is still waiting
        for confirmation. A waiting request is spelled out after the name."""
        action = self.actions.get(name)
        if action is None:
            return
        if name in self.pending:
            on = self.pending[name][0]
            action.setChecked(on)
            action.setText(f"{name}   (switching {'on' if on else 'off'}...)")
        else:
            action.setChecked(self.active.get(name, False))
            action.setText(name)

    def request_effect(self, name, on):
        """The user ticked or unticked an effect. Ask the effect program to
        switch it, and keep asking (see check_requests) until it confirms."""
        self.pending[name] = (on, time.monotonic() + REQUEST_TIMEOUT_S)
        self.sendto(f"!effect {'on' if on else 'off'} {name}".encode("utf-8"))
        self.show_effect_state(name)
        self.update_status()

    def check_requests(self):
        """Every REQUEST_RESEND_MS: repeat each request that is still waiting, or
        give up on it once it has waited REQUEST_TIMEOUT_S, putting its tick back."""
        now = time.monotonic()
        for name, (on, deadline) in list(self.pending.items()):
            if now >= deadline:
                del self.pending[name]
                self.show_effect_state(name)
                self.notice = (f'"{name}" did not switch {"on" if on else "off"}. Is the audio running?', now)
            else:
                self.sendto(f"!effect {'on' if on else 'off'} {name}".encode("utf-8"))
        self.update_status()

    def on_active(self, name, on):
        """The effect program reports an effect's state."""
        if name not in self.actions:
            return                      # an effect this panel doesn't know (yet)
        self.active[name] = on
        if name in self.pending and self.pending[name][0] == on:
            del self.pending[name]      # confirmed
        self.show_effect_state(name)
        box = self.boxes.get(name)
        if box is not None:
            box.set_switched_on(on)
        self.update_status()

    # -- building the panel --------------------------------------------------
    def new_grid(self):
        """Start an empty grid for the sets of controls. Giving the scroll area
        a new widget also deletes the old one, and every control in it."""
        self.controls_area = QGridLayout()
        self.content = QWidget()
        self.content.setLayout(self.controls_area)
        self.scroll.setWidget(self.content)
        self.controls = {}
        self.boxes = {}

    def build(self):
        """Build the panel from the descriptions: one box for each effect that is
        switched on and has controls, in the effect program's order. Inside its
        box, each control goes into the row its description asks for."""
        self.new_grid()
        shown = [e for e in self.effects if self.active.get(e["name"]) and e["controls"]]
        for e in shown:
            box = ControlGroup(e["name"], e["color"])
            for spec in e["controls"]:
                self.add_control(box.row(spec["row"]), spec)
            box.finish()
            self.boxes[e["name"]] = box
        self.shown = {e["name"] for e in shown}

        if not shown:
            empty = QLabel("No effects are switched on. Use the Effects menu, then Regenerate.")
            empty.setAlignment(Qt.AlignCenter)
            empty.setStyleSheet("color: gray;")
            self.controls_area.addWidget(empty, 0, 0)
        else:
            # Put the boxes on the grid. arrange() decides which cells each slot
            # covers. The boxes in a slot go side by side, each as wide as the
            # number of controls across it.
            columns = 0
            for slot in arrange(list(self.boxes.values())):
                band = QHBoxLayout()
                for box in slot["boxes"]:
                    band.addWidget(box, box.widest_row())
                self.controls_area.addLayout(band, slot["top"], slot["left"],
                                             slot["bottom"] - slot["top"],
                                             slot["right"] - slot["left"])
                columns = max(columns, slot["right"])

            # Give every grid column an equal share of the window's width.
            for column in range(columns):
                self.controls_area.setColumnStretch(column, 1)

        self.update_status()
        # Size the window once Qt has finished laying out the new controls.
        QTimer.singleShot(0, self.fit_to_screen)
        self.heartbeat.start(1000)
        self.send_all()

    def add_control(self, row, spec):
        # The widget starts where the control is now in the effect program, so
        # building the panel (and the send_all() after it) never moves anything.
        widget = WIDGETS[spec["type"]](spec["label"], spec["value"], spec["units"],
                                       spec["positions"])
        self.controls[spec["name"]] = widget
        row.addWidget(widget)
        # "n=name" makes this control remember its own name. Without it, every
        # control would end up using whatever name was set last.
        widget.valueChanged.connect(lambda v, n=spec["name"]: self.send(n, v))

    def is_out_of_date(self):
        """Whether the effects switched on differ from the ones on the panel.
        (Effects with no controls are never on the panel, so they don't count.)"""
        on = {e["name"] for e in self.effects if self.active.get(e["name"]) and e["controls"]}
        return on != self.shown

    def update_status(self):
        """The status line, and the Regenerate button's highlight."""
        host, port = self.addr
        now = time.monotonic()
        if self.last_heard is None:
            parts = [f"Waiting for the effect program on udp://{host}:{port}..."]
        elif now - self.last_heard > NO_CONNECTION_S:
            parts = [f"No connection to the effect program (udp://{host}:{port})"]
        else:
            parts = [f"{len(self.controls)} controls in {len(self.shown)} effects  <->  udp://{host}:{port}"]

        if self.want_description and self.effects:
            parts.append("Regenerating...")
        stale = bool(self.effects) and not self.want_description and self.is_out_of_date()
        if stale:
            parts.append("Effects have changed: press Regenerate")
        if self.notice is not None:
            if now - self.notice[1] < NOTICE_S:
                parts.append(self.notice[0])
            else:
                self.notice = None
        self.status.setText("     ".join(parts))
        self.regenerate_button.setStyleSheet(STALE_BUTTON_STYLE if stale else "")

    def fit_to_screen(self):
        """Make the window as big as its controls want, but no bigger than the
        free part of the screen (the screen minus the taskbar). Where the window
        is too small, the knobs shrink. The window is then moved, if needed, so
        none of it is under the taskbar or off the screen."""
        screen = (self.screen() or QApplication.primaryScreen()).availableGeometry()

        # The size the controls want, plus the room around them: the window's
        # margins, the top bar, the status line, and a scroll bar's width in
        # case one appears.
        layout = self.layout()
        margins = layout.contentsMargins()
        spacing = layout.spacing()
        bar = self.scroll.verticalScrollBar().sizeHint().width()
        top_bar = layout.itemAt(0).sizeHint()
        want_w = max(self.content.sizeHint().width(), top_bar.width()) + margins.left() + margins.right() + bar
        want_h = (self.content.sizeHint().height() + margins.top() + margins.bottom()
                  + top_bar.height() + 2 * spacing + self.status.sizeHint().height())

        # The title bar and borders aren't part of the window's own size. Once
        # the window is showing, Qt knows how big they are; before that, guess.
        frame_w = self.frameGeometry().width() - self.width()
        frame_h = self.frameGeometry().height() - self.height()
        if frame_h <= 0:
            frame_w, frame_h = 16, 40

        self.resize(min(want_w, screen.width() - frame_w),
                    min(want_h, screen.height() - frame_h))

        # Keep the whole window, title bar included, on the free part of the screen.
        frame = self.frameGeometry()
        x = min(max(frame.left(), screen.left()), screen.right() - frame.width() + 1)
        y = min(max(frame.top(), screen.top()), screen.bottom() - frame.height() + 1)
        self.move(max(x, screen.left()), max(y, screen.top()))


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--host", default="127.0.0.1")
    p.add_argument("--port", type=int, default=9001)
    args, qt_args = p.parse_known_args()

    app = QApplication([sys.argv[0]] + qt_args)
    panel = ControlPanel(args.host, args.port)
    panel.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
