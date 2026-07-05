# vision_ui.py
from __future__ import annotations

import json, socket, sys
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from typing import Any, Dict, Optional, Tuple

from PySide6.QtCore import Qt, QTimer, QSize
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QDoubleSpinBox,
    QFileDialog,
    QGridLayout,
    QGroupBox,
    QLabel,
    QLineEdit,
    QMainWindow,
    QPushButton,
    QScrollArea,
    QSizePolicy,
    QSlider,
    QSpinBox,
    QVBoxLayout,
    QWidget,
)

def now_ts() -> str:
    return datetime.now().strftime("%H:%M:%S")

class TcpJsonClient:
    """Client TCP simplu: trimite JSON pe o linie (newline delimited)."""

    def __init__(self) -> None:
        self._sock: Optional[socket.socket] = None

    @property
    def is_connected(self) -> bool:
        return self._sock is not None

    def connect(self, host: str, port: int, timeout_s: float = 1.0) -> bool:
        self.disconnect()
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout_s)
        try:
            s.connect((host, port))
        except Exception:
            try:
                s.close()
            except Exception:
                pass
            self._sock = None
            return False

        s.settimeout(0.3)
        self._sock = s
        return True

    def disconnect(self) -> None:
        if self._sock is None:
            return
        try:
            self._sock.shutdown(socket.SHUT_RDWR)
        except Exception:
            pass
        try:
            self._sock.close()
        except Exception:
            pass
        self._sock = None

    def send_line(self, payload: Dict[str, Any]) -> bool:
        if self._sock is None:
            return False
        try:
            msg = json.dumps(payload, ensure_ascii=False)
            self._sock.sendall((msg + "\n").encode("utf-8"))
            return True
        except Exception:
            self.disconnect()
            return False

def mk_dspin(min_v: float, max_v: float, step: float, decimals: int, suffix: str = "") -> QDoubleSpinBox:
    sb = QDoubleSpinBox()
    sb.setRange(min_v, max_v)
    sb.setSingleStep(step)
    sb.setDecimals(decimals)
    sb.setKeyboardTracking(False)
    if suffix:
        sb.setSuffix(suffix)
    sb.setMinimumWidth(110)
    sb.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)
    return sb

def mk_slider_0_100() -> QSlider:
    s = QSlider(Qt.Horizontal)
    s.setRange(0, 100)
    s.setSingleStep(1)
    s.setPageStep(5)
    s.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)
    return s

@dataclass(frozen=True)
class RxLabel:
    label: str
    reason: str

def classify_eye(sph: float, cyl: float, add: float) -> Tuple[str, str]:
    parts = []
    reasons = []
    has_sph = abs(sph) > 0.01
    has_cyl = abs(cyl) > 0.01
    has_add = add > 0.01

    if has_cyl:
        if sph < -0.01:
            parts.append("Astigmatism miopic compus")
            reasons.append(f"CYL={cyl:.2f}, SPH={sph:.2f} (<0)")
        elif sph > 0.01:
            parts.append("Astigmatism hipermetropic compus")
            reasons.append(f"CYL={cyl:.2f}, SPH={sph:.2f} (>0)")
        else:
            parts.append("Astigmatism simplu")
            reasons.append(f"CYL={cyl:.2f}, SPH~0")
    else:
        if has_sph:
            if sph < 0:
                parts.append("Miopie")
                reasons.append(f"SPH={sph:.2f} < 0")
            else:
                parts.append("Hipermetropie")
                reasons.append(f"SPH={sph:.2f} > 0")

    if has_add:
        parts.append("Prezbitism (ADD)")
        reasons.append(f"ADD={add:.2f} > 0")

    if not parts:
        return "Reteta neutra", "SPH~0, CYL~0, ADD~0"
    return " + ".join(parts), "; ".join(reasons)

def classify_rx(left: Dict[str, float], right: Dict[str, float]) -> RxLabel:
    ll, lr = classify_eye(left["sph"], left["cyl"], left["add"])
    rl, rr = classify_eye(right["sph"], right["cyl"], right["add"])
    if ll == rl:
        label = f"{ll} (ambii ochi)"
    else:
        label = f"Stanga: {ll} | Dreapta: {rl}"
    reason = f"L: {lr} | R: {rr}"
    return RxLabel(label=label, reason=reason)

class VisionUi(QMainWindow):
    EFFECTS = [
        ("Vedere normala", "PASSTHROUGH"),
        ("Miopie", "MYOPIA"),
        ("Hipermetropie", "HYPEROPIA"),
        ("Astigmatism", "ASTIGMATISM"),
        ("Prezbitism", "PRESBYOPIA"),
        ("Ajutor degenerare maculara", "MACULAR_AID"),
        ("Daltonism - Protan", "COLORBLIND_PROTAN"),
        ("Daltonism - Deutan", "COLORBLIND_DEUTAN"),
        ("Daltonism - Tritan", "COLORBLIND_TRITAN"),
        ("Strabism (PRISM)", "STRABISMUS"),
        ("Cataracta", "CATARACT"),
        ("Glaucom", "GLAUCOMA"),
    ]

    MODES = [
        ("Efect singular (manual)", "SINGLE"),
        ("Reteta completa (Rx Combined)", "RX_COMBINED"),
    ]

    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("Vision Simulator UI (PySide6)")
        self.resize(1360, 860)
        self.setMinimumSize(QSize(1024, 720))

        self.client = TcpJsonClient()
        self._suppress = False
        self._last_rx_label: Optional[str] = None

        # Retinem severitatea anterioara pentru daltonism 
        self._cb_prev_sev: int = 0  # inainte era 100

        # Log in consola (fara panou UI)
        self._in_memory_log: list[str] = []
        try:
            sys.stdout.reconfigure(encoding="utf-8", errors="replace")
        except Exception:
            pass

        self.send_timer = QTimer(self)
        self.send_timer.setSingleShot(True)
        self.send_timer.setInterval(90)
        self.send_timer.timeout.connect(self.send_now)

        self.spin_timer = QTimer(self)
        self.spin_timer.setSingleShot(True)
        self.spin_timer.setInterval(140)
        self.spin_timer.timeout.connect(self.send_now)

        self._build_ui()
        self._apply_style()
        self._update_enabled_controls()
        self._update_rx_label(force=True)

    # ---------------- UI layout ----------------
    def _build_ui(self) -> None:
        # IMPORTANT: Nu construim panoul "Payload/Log".
        left_controls = self._build_controls_panel()
        self.setCentralWidget(left_controls)

    def _build_controls_panel(self) -> QWidget:
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        container = QWidget()
        scroll.setWidget(container)

        root = QVBoxLayout(container)
        root.setContentsMargins(10, 10, 10, 10)
        root.setSpacing(10)
        root.addWidget(self._build_connection_group())
        root.addWidget(self._build_actions_group())
        root.addWidget(self._build_content_group())
        root.addWidget(self._build_mode_group())
        root.addWidget(self._build_effect_group())
        root.addWidget(self._build_prescription_group())
        root.addWidget(self._build_effect_params_group())
        root.addStretch(1)
        return scroll

    # ---------------- Grupuri ----------------
    def _build_connection_group(self) -> QGroupBox:
        box = QGroupBox("Conexiune (TCP)")
        lay = QGridLayout(box)

        self.host_edit = QLineEdit("127.0.0.1")
        self.port_spin = QSpinBox()
        self.port_spin.setRange(1, 65535)
        self.port_spin.setValue(5005)
        self.port_spin.setFixedWidth(90)

        self.connect_btn = QPushButton("Connect/Conecteaza")
        self.disconnect_btn = QPushButton("Disconnect/Deconecteaza")
        self.disconnect_btn.setEnabled(False)

        self.connect_btn.clicked.connect(self._connect_clicked)
        self.disconnect_btn.clicked.connect(self._disconnect_clicked)

        self.auto_send_cb = QCheckBox("Auto-send (release/editingFinished)")
        self.auto_send_cb.setChecked(True)

        self.auto_send_after_cmd_cb = QCheckBox("Auto-send parametri dupa comenzi")
        self.auto_send_after_cmd_cb.setChecked(True)

        self.status_lbl = QLabel("Status: Deconectat")
        self.status_lbl.setStyleSheet("font-weight:600; color:#a00;")

        lay.addWidget(QLabel("Host:"), 0, 0)
        lay.addWidget(self.host_edit, 0, 1)
        lay.addWidget(QLabel("Port:"), 0, 2)
        lay.addWidget(self.port_spin, 0, 3)
        lay.addWidget(self.connect_btn, 0, 4)
        lay.addWidget(self.disconnect_btn, 0, 5)
        lay.addWidget(self.status_lbl, 1, 0, 1, 6)
        lay.addWidget(self.auto_send_cb, 2, 0, 1, 3)
        lay.addWidget(self.auto_send_after_cmd_cb, 2, 3, 1, 3)
        return box

    def _build_actions_group(self) -> QGroupBox:
        box = QGroupBox("Actiuni")
        lay = QGridLayout(box)

        b_send = QPushButton("Send now/Trimite acum")
        b_send.clicked.connect(self.send_now)

        b_reset = QPushButton("Reset/Reseteaza (toate)")
        b_reset.clicked.connect(self._reset_all)

        b_save = QPushButton("Save profile/Saveaza profilul (JSON)")
        b_save.clicked.connect(self._save_profile)

        b_load = QPushButton("Load profile/Incarca profilul (JSON)")
        b_load.clicked.connect(self._load_profile)

        lay.addWidget(b_send, 0, 0, 1, 2)
        lay.addWidget(b_reset, 0, 2, 1, 2)
        lay.addWidget(b_save, 1, 0, 1, 2)
        lay.addWidget(b_load, 1, 2, 1, 2)
        return box

    def _build_content_group(self) -> QGroupBox:
        box = QGroupBox("Continut")
        lay = QGridLayout(box)

        b_img = QPushButton("Load image/Incarca imaginea...")
        b_folder = QPushButton("Set image folder/Seteaza folder cu imagini...")
        b_prev = QPushButton("Prev image/Imaginea anterioara")
        b_next = QPushButton("Next image/Imaginea urmatoare")
        b_reload = QPushButton("Reload/Reincarca")

        b_img.clicked.connect(self._cmd_load_image)
        b_folder.clicked.connect(self._cmd_set_folder)
        b_prev.clicked.connect(lambda: self._send_cmd({"cmd": "previousImage"}))
        b_next.clicked.connect(lambda: self._send_cmd({"cmd": "nextImage"}))
        b_reload.clicked.connect(self._cmd_reload)

        lay.addWidget(b_img, 0, 0, 1, 2)
        lay.addWidget(b_folder, 1, 0, 1, 2)
        lay.addWidget(b_prev, 2, 0)
        lay.addWidget(b_next, 2, 1)
        lay.addWidget(b_reload, 3, 0, 1, 2)
        return box

    def _build_mode_group(self) -> QGroupBox:
        box = QGroupBox("Mod de lucru")
        lay = QGridLayout(box)

        self.mode_combo = QComboBox()
        for name, key in self.MODES:
            self.mode_combo.addItem(name, key)
        self.mode_combo.currentIndexChanged.connect(self._mode_changed)

        self.rx_label = QLabel("Clasificare: -")
        self.rx_label.setStyleSheet("color:#bbb; font-weight:600;")

        lay.addWidget(QLabel("Mod:"), 0, 0)
        lay.addWidget(self.mode_combo, 0, 1)
        lay.addWidget(self.rx_label, 1, 0, 1, 2)
        return box

    def _build_effect_group(self) -> QGroupBox:
        box = QGroupBox("Efect (doar in modul 'Efect singular')")
        lay = QVBoxLayout(box)

        self.effect_combo = QComboBox()
        for name, key in self.EFFECTS:
            self.effect_combo.addItem(name, key)
        self.effect_combo.currentIndexChanged.connect(self._effect_changed)

        lay.addWidget(QLabel("Efect:"))
        lay.addWidget(self.effect_combo)
        return box

    def _build_prescription_group(self) -> QGroupBox:
        box = QGroupBox("Reteta (SPH / CYL / AXIS / ADD)")
        grid = QGridLayout(box)
        grid.setColumnStretch(1, 1)
        grid.setColumnStretch(2, 1)

        grid.addWidget(QLabel(""), 0, 0)
        grid.addWidget(QLabel("Stanga"), 0, 1)
        grid.addWidget(QLabel("Dreapta"), 0, 2)

        self.left_sph = mk_dspin(-10, 10, 0.25, 2, " D")
        self.right_sph = mk_dspin(-10, 10, 0.25, 2, " D")
        self.left_cyl = mk_dspin(-6, 6, 0.25, 2, " D")
        self.right_cyl = mk_dspin(-6, 6, 0.25, 2, " D")
        self.left_axis = mk_dspin(0, 180, 1.0, 0, " deg")
        self.right_axis = mk_dspin(0, 180, 1.0, 0, " deg")
        self.left_add = mk_dspin(0, 4, 0.25, 2, " D")
        self.right_add = mk_dspin(0, 4, 0.25, 2, " D")

        def hook(sb: QDoubleSpinBox) -> None:
            sb.editingFinished.connect(self._schedule_send)
            sb.valueChanged.connect(self._schedule_spin_send)

        for sb in (
            self.left_sph,
            self.right_sph,
            self.left_cyl,
            self.right_cyl,
            self.left_axis,
            self.right_axis,
            self.left_add,
            self.right_add,
        ):
            hook(sb)

        grid.addWidget(QLabel("SPH:"), 1, 0)
        grid.addWidget(self.left_sph, 1, 1)
        grid.addWidget(self.right_sph, 1, 2)

        grid.addWidget(QLabel("CYL:"), 2, 0)
        grid.addWidget(self.left_cyl, 2, 1)
        grid.addWidget(self.right_cyl, 2, 2)

        grid.addWidget(QLabel("AXIS:"), 3, 0)
        grid.addWidget(self.left_axis, 3, 1)
        grid.addWidget(self.right_axis, 3, 2)

        grid.addWidget(QLabel("ADD:"), 4, 0)
        grid.addWidget(self.left_add, 4, 1)
        grid.addWidget(self.right_add, 4, 2)
        return box

    def _build_effect_params_group(self) -> QGroupBox:
        box = QGroupBox("Parametri efecte")
        lay = QGridLayout(box)
        lay.setColumnStretch(1, 1)
        lay.setColumnStretch(3, 1)

        # Daltonism: tip + severitate
        self.cb_type = QComboBox()
        self.cb_type.addItem("Fara daltonism", -1)
        self.cb_type.addItem("Protan", 0)
        self.cb_type.addItem("Deutan", 1)
        self.cb_type.addItem("Tritan", 2)
        # Handler special (altfel slider-ul nu se activeaza corect in RX_COMBINED)
        self.cb_type.currentIndexChanged.connect(self._on_cb_type_changed)

        self.cb_severity = mk_slider_0_100()
        self.cb_sev_lbl = QLabel("100%")
        self.cb_severity.valueChanged.connect(lambda v: self.cb_sev_lbl.setText(f"{v}%"))
        self.cb_severity.sliderReleased.connect(self._schedule_send)

        # Default: fara daltonism (0%)
        idx_none = self.cb_type.findData(-1)
        if idx_none != -1:
            self.cb_type.setCurrentIndex(idx_none)
        self.cb_severity.setValue(0)
        self.cb_sev_lbl.setText("0%")

        # Strabism: mix + prism
        self.strab_mix = mk_slider_0_100()
        self.strab_mix_lbl = QLabel("50%")
        self.strab_mix.valueChanged.connect(lambda v: self.strab_mix_lbl.setText(f"{v}%"))
        self.strab_mix.sliderReleased.connect(self._schedule_send)

        self.prism_x = mk_dspin(-20, 20, 0.25, 2, " PD")
        self.prism_y = mk_dspin(-20, 20, 0.25, 2, " PD")
        self.prism_scale = mk_dspin(0, 10, 0.25, 2, " px/PD")
        for sb in (self.prism_x, self.prism_y, self.prism_scale):
            sb.editingFinished.connect(self._schedule_send)
            sb.valueChanged.connect(self._schedule_spin_send)

        # Prezbitism: zona near + latime tranzitie + model
        self.near_zone_bottom = mk_dspin(0.0, 0.45, 0.05, 2, "")
        self.near_zone_top = mk_dspin(0.00, 1.0, 0.05, 2, "") # original 0.55 primul nr
        self.transition_width = mk_dspin(0.00, 0.45, 0.05, 2, "") # original 0.05 primul nr
        self.presbyopia_model = QComboBox()
        self.presbyopia_model.addItem("Curba (pow)", 0)
        self.presbyopia_model.addItem("Latime (width)", 1)

        self.near_zone_bottom.setValue(0.15)
        self.near_zone_top.setValue(0.65)
        self.transition_width.setValue(0.20)
        self.presbyopia_model.setCurrentIndex(0)

        for sb in (self.near_zone_bottom, self.near_zone_top, self.transition_width):
            sb.editingFinished.connect(self._schedule_send)
            sb.valueChanged.connect(self._schedule_spin_send)
        self.presbyopia_model.currentIndexChanged.connect(self._schedule_send)

        # Cataracta + glaucom: severitate
        self.cataract = mk_slider_0_100()
        self.cataract_lbl = QLabel("0%")
        self.cataract.valueChanged.connect(lambda v: self.cataract_lbl.setText(f"{v}%"))
        self.cataract.sliderReleased.connect(self._schedule_send)

        self.glaucoma = mk_slider_0_100()
        self.glaucoma_lbl = QLabel("0%")
        self.glaucoma.valueChanged.connect(lambda v: self.glaucoma_lbl.setText(f"{v}%"))
        self.glaucoma.sliderReleased.connect(self._schedule_send)

        # Macular aid
        self.mac_over_rx = QCheckBox("Macular peste RX (RX_COMBINED)")
        self.mac_over_rx.setChecked(True)
        self.mac_over_rx.stateChanged.connect(self._schedule_send)

        self.mac_contrast = mk_dspin(0.5, 2.5, 0.05, 2, "")
        self.mac_gamma = mk_dspin(0.5, 2.2, 0.05, 2, "")
        self.mac_sharpen = mk_dspin(0.0, 2.5, 0.05, 2, "")
        self.mac_edge = mk_dspin(0.0, 2.5, 0.05, 2, "")
        self.mac_saturation = mk_dspin(0.0, 2.0, 0.05, 2, "")

        self.mac_contrast.setValue(1.2)
        self.mac_gamma.setValue(1.0)
        self.mac_sharpen.setValue(1.0)
        self.mac_edge.setValue(1.0)
        self.mac_saturation.setValue(1.0)

        for sb in (self.mac_contrast, self.mac_gamma, self.mac_sharpen, self.mac_edge, self.mac_saturation):
            sb.editingFinished.connect(self._schedule_send)
            sb.valueChanged.connect(self._schedule_spin_send)

        # Layout
        r = 0
        lay.addWidget(QLabel("Daltonism tip:"), r, 0)
        lay.addWidget(self.cb_type, r, 1)
        lay.addWidget(QLabel("Severitate:"), r, 2)
        lay.addWidget(self.cb_severity, r, 3)
        lay.addWidget(self.cb_sev_lbl, r, 4)
        r += 1

        lay.addWidget(QLabel("Strabism mix:"), r, 0)
        lay.addWidget(self.strab_mix, r, 1, 1, 3)
        lay.addWidget(self.strab_mix_lbl, r, 4)
        r += 1

        lay.addWidget(QLabel("PRSM X:"), r, 0)
        lay.addWidget(self.prism_x, r, 1)
        lay.addWidget(QLabel("PRSM Y:"), r, 2)
        lay.addWidget(self.prism_y, r, 3)
        r += 1

        lay.addWidget(QLabel("Prism scale:"), r, 0)
        lay.addWidget(self.prism_scale, r, 1)
        r += 1

        lay.addWidget(QLabel("Near bottom:"), r, 0)
        lay.addWidget(self.near_zone_bottom, r, 1)
        lay.addWidget(QLabel("Near top:"), r, 2)
        lay.addWidget(self.near_zone_top, r, 3)
        r += 1

        lay.addWidget(QLabel("Transition width:"), r, 0)
        lay.addWidget(self.transition_width, r, 1)
        lay.addWidget(QLabel("Model:"), r, 2)
        lay.addWidget(self.presbyopia_model, r, 3)
        r += 1

        lay.addWidget(QLabel("Cataracta:"), r, 0)
        lay.addWidget(self.cataract, r, 1, 1, 3)
        lay.addWidget(self.cataract_lbl, r, 4)
        r += 1

        lay.addWidget(QLabel("Glaucom:"), r, 0)
        lay.addWidget(self.glaucoma, r, 1, 1, 3)
        lay.addWidget(self.glaucoma_lbl, r, 4)
        r += 1

        lay.addWidget(self.mac_over_rx, r, 0, 1, 2)
        r += 1

        lay.addWidget(QLabel("Contrast macular:"), r, 0)
        lay.addWidget(self.mac_contrast, r, 1)
        lay.addWidget(QLabel("Gamma:"), r, 2)
        lay.addWidget(self.mac_gamma, r, 3)
        r += 1

        lay.addWidget(QLabel("Sharpen:"), r, 0)
        lay.addWidget(self.mac_sharpen, r, 1)
        lay.addWidget(QLabel("Contururi:"), r, 2)
        lay.addWidget(self.mac_edge, r, 3)
        r += 1

        lay.addWidget(QLabel("Saturatie:"), r, 0)
        lay.addWidget(self.mac_saturation, r, 1)

        return box

    # ---------------- Daltonism UX ----------------
    def _on_cb_type_changed(self) -> None:
        # Cand user selecteaza "Fara daltonism", punem severitatea 0 si dezactivam slider-ul.
        if self._suppress:
            return

        t = int(self.cb_type.currentData())
        if t < 0:
            self._cb_prev_sev = int(self.cb_severity.value())
            if self._cb_prev_sev < 0:
                self._cb_prev_sev = 0
            if int(self.cb_severity.value()) != 0:
                self.cb_severity.setValue(0)
            self.cb_sev_lbl.setText("0%")
        else:
            if int(self.cb_severity.value()) == 0:
                restore = self._cb_prev_sev if self._cb_prev_sev > 0 else 100
                self.cb_severity.setValue(int(restore))

        self._update_enabled_controls()
        self._schedule_send(force=True)

    # ---------------- Evenimente & log ----------------
    def _log(self, msg: str) -> None:
        line = f"[{now_ts()}] {msg}"
        self._in_memory_log.append(line)
        print(line)

    def _mode_changed(self) -> None:
        self._update_enabled_controls()
        self._update_rx_label(force=True)
        self._schedule_send(force=True)

    def _effect_changed(self) -> None:
        self._update_enabled_controls()
        self._update_rx_label(force=True)
        self._schedule_send(force=True)

    def _update_rx_label(self, force: bool = False) -> None:
        L = {"sph": float(self.left_sph.value()), "cyl": float(self.left_cyl.value()), "add": float(self.left_add.value())}
        R = {"sph": float(self.right_sph.value()), "cyl": float(self.right_cyl.value()), "add": float(self.right_add.value())}
        rx = classify_rx(L, R)
        self.rx_label.setText(f"Clasificare: {rx.label}")

        if force or self._last_rx_label != rx.label:
            self._last_rx_label = rx.label
            self._log(f"Clasificare Rx: {rx.label} | {rx.reason}")

    def _schedule_send(self, force: bool = False) -> None:
        if self._suppress:
            return
        self._update_rx_label()
        if not self.auto_send_cb.isChecked() and not force:
            return
        self.send_timer.start()

    def _schedule_spin_send(self, *_: object) -> None:
        if self._suppress or not self.auto_send_cb.isChecked():
            return
        self._update_rx_label()
        self.spin_timer.start()

    def _update_enabled_controls(self) -> None:
        mode = self.mode_combo.currentData()
        if mode == "RX_COMBINED":
            t = int(self.cb_type.currentData())
            # daca nu e "Fara daltonism" si slider-ul e pe 100, coboram la default
            if t >= 0 and int(self.cb_severity.value()) == 100:
                self.cb_severity.setValue(self._cb_prev_sev)
        eff = self.effect_combo.currentData()

        self.effect_combo.setEnabled(mode == "SINGLE")

        if mode == "RX_COMBINED":
            for sb in (
                self.left_sph,
                self.right_sph,
                self.left_cyl,
                self.right_cyl,
                self.left_axis,
                self.right_axis,
                self.left_add,
                self.right_add,
            ):
                sb.setEnabled(True)
        else:
            is_myopia = eff == "MYOPIA"
            is_hyper = eff == "HYPEROPIA"
            is_astig = eff == "ASTIGMATISM"
            is_add = eff == "PRESBYOPIA"

            sph_enabled = is_myopia or is_hyper or is_astig
            cyl_axis_enabled = is_astig
            add_enabled = is_add

            self.left_sph.setEnabled(sph_enabled)
            self.right_sph.setEnabled(sph_enabled)
            self.left_cyl.setEnabled(cyl_axis_enabled)
            self.right_cyl.setEnabled(cyl_axis_enabled)
            self.left_axis.setEnabled(cyl_axis_enabled)
            self.right_axis.setEnabled(cyl_axis_enabled)
            self.left_add.setEnabled(add_enabled)
            self.right_add.setEnabled(add_enabled)

        effective_eff = "RX_COMBINED" if mode == "RX_COMBINED" else eff
        rx_mode = (mode == "RX_COMBINED")

        is_colorblind_singular = effective_eff in ("COLORBLIND_PROTAN", "COLORBLIND_DEUTAN", "COLORBLIND_TRITAN")
        is_strab = effective_eff in ("STRABISMUS", "RX_COMBINED")
        is_cataract = (effective_eff == "CATARACT") or rx_mode
        is_glaucoma = (effective_eff == "GLAUCOMA") or rx_mode
        is_macular = effective_eff in ("MACULAR_AID", "RX_COMBINED")
        is_presby_params = effective_eff in ("PRESBYOPIA", "RX_COMBINED")

        # Daltonism:
        # - in SINGLE: tipul e dictat de efectul ales (Protan/Deutan/Tritan)
        # - in RX_COMBINED: user poate alege inclusiv "Fara daltonism"
        cb_map = {"COLORBLIND_PROTAN": 0, "COLORBLIND_DEUTAN": 1, "COLORBLIND_TRITAN": 2}
        if mode == "SINGLE" and eff in cb_map:
            want = cb_map[eff]
            if int(self.cb_type.currentData()) != want:
                self._suppress = True
                try:
                    idx = self.cb_type.findData(want)
                    if idx != -1:
                        self.cb_type.setCurrentIndex(idx)
                finally:
                    self._suppress = False
            self.cb_type.setEnabled(False)
            self.cb_severity.setEnabled(True)
        else:
            self.cb_type.setEnabled(rx_mode or is_colorblind_singular)
            no_cb = int(self.cb_type.currentData()) < 0
            self.cb_severity.setEnabled((rx_mode or is_colorblind_singular) and (not no_cb))

        self.strab_mix.setEnabled(is_strab)
        self.prism_x.setEnabled(is_strab)
        self.prism_y.setEnabled(is_strab)
        self.prism_scale.setEnabled(is_strab)

        self.near_zone_bottom.setEnabled(is_presby_params)
        self.near_zone_top.setEnabled(is_presby_params)
        self.transition_width.setEnabled(is_presby_params)
        self.presbyopia_model.setEnabled(is_presby_params)

        self.cataract.setEnabled(is_cataract)
        self.glaucoma.setEnabled(is_glaucoma)

        self.mac_contrast.setEnabled(is_macular)
        self.mac_gamma.setEnabled(is_macular)
        self.mac_sharpen.setEnabled(is_macular)
        self.mac_edge.setEnabled(is_macular)
        self.mac_saturation.setEnabled(is_macular)
        self.mac_over_rx.setEnabled(effective_eff == "RX_COMBINED")

        self._apply_sph_sign_constraints()

    def _apply_sph_sign_constraints(self) -> None:
        mode = self.mode_combo.currentData()
        eff = self.effect_combo.currentData()

        if mode != "SINGLE":
            self.left_sph.setRange(-10, 10)
            self.right_sph.setRange(-10, 10)
            return

        if eff == "MYOPIA":
            self.left_sph.setRange(-10, 0)
            self.right_sph.setRange(-10, 0)
            if self.left_sph.value() > 0:
                self.left_sph.setValue(-abs(self.left_sph.value()))
            if self.right_sph.value() > 0:
                self.right_sph.setValue(-abs(self.right_sph.value()))
        elif eff == "HYPEROPIA":
            self.left_sph.setRange(0, 10)
            self.right_sph.setRange(0, 10)
            if self.left_sph.value() < 0:
                self.left_sph.setValue(abs(self.left_sph.value()))
            if self.right_sph.value() < 0:
                self.right_sph.setValue(abs(self.right_sph.value()))
        else:
            self.left_sph.setRange(-10, 10)
            self.right_sph.setRange(-10, 10)

    # ---------------- Payload ----------------
    def _build_payload(self) -> Dict[str, Any]:
        mode = self.mode_combo.currentData()
        effect = "RX_COMBINED" if mode == "RX_COMBINED" else self.effect_combo.currentData()

        mac_enable = True
        if effect == "RX_COMBINED":
            mac_enable = self.mac_over_rx.isChecked()

        t_cb = int(self.cb_type.currentData())
        sev_cb = 0.0 if t_cb < 0 else float(self.cb_severity.value()) / 100.0

        payload: Dict[str, Any] = {
            "effect": effect,
            "left": {
                "sph": float(self.left_sph.value()),
                "cyl": float(self.left_cyl.value()),
                "axis": float(self.left_axis.value()),
                "add": float(self.left_add.value()),
            },
            "right": {
                "sph": float(self.right_sph.value()),
                "cyl": float(self.right_cyl.value()),
                "axis": float(self.right_axis.value()),
                "add": float(self.right_add.value()),
            },
            "colorBlindType": t_cb,
            "colorBlindSeverity": sev_cb,
            "cataractSeverity": float(self.cataract.value()) / 100.0,
            "glaucomaSeverity": float(self.glaucoma.value()) / 100.0,
            "strabismus": {
                "mix": float(self.strab_mix.value()) / 100.0,
                "prismX": float(self.prism_x.value()),
                "prismY": float(self.prism_y.value()),
                "prismScalePx": float(self.prism_scale.value()),
                "angle": 10.0,
                "offsetPx": 12.0,
            },
            "presbyopiaZones": {
                "nearBottom": float(self.near_zone_bottom.value()),
                "nearTop": float(self.near_zone_top.value()),
                "transitionWidth": float(self.transition_width.value()),
            },
            "presbyopiaModel": int(self.presbyopia_model.currentData()),
            "macularAid": {
                "contrast": float(self.mac_contrast.value()),
                "sharpen": float(self.mac_sharpen.value()),
                "edge": float(self.mac_edge.value()),
                "gamma": float(self.mac_gamma.value()),
                "saturation": float(self.mac_saturation.value()),
                "enable": bool(mac_enable),
            },
        }

        L = {"sph": payload["left"]["sph"], "cyl": payload["left"]["cyl"], "add": payload["left"]["add"]}
        R = {"sph": payload["right"]["sph"], "cyl": payload["right"]["cyl"], "add": payload["right"]["add"]}
        payload["rxLabel"] = classify_rx(L, R).label
        return payload

    def _send_payload(self, payload: Dict[str, Any], tag: str) -> None:
        if not self.client.is_connected:
            self.status_lbl.setText("Status: Deconectat (nu s-a trimis)")
            self.status_lbl.setStyleSheet("font-weight:600; color:#a00;")
            self._log(f"{tag} FAILED (not connected)")
            return

        ok = self.client.send_line(payload)
        if ok:
            self.status_lbl.setText("Status: Conectat (trimis OK)")
            self.status_lbl.setStyleSheet("font-weight:600; color:#080;")
            self._log(f"{tag} OK")
        else:
            self.status_lbl.setText("Status: Eroare la trimitere (reconnect necesar)")
            self.status_lbl.setStyleSheet("font-weight:600; color:#a00;")
            self._log(f"{tag} FAILED (socket)")

    def send_now(self) -> None:
        self._send_payload(self._build_payload(), "PARAM")

    def _send_cmd(self, cmd: Dict[str, Any]) -> None:
        self._log(f"CMD -> {cmd.get('cmd', '')}")
        self._send_payload(cmd, "CMD")
        if self.auto_send_after_cmd_cb.isChecked():
            self.send_now()

    # ---------------- TCP ----------------
    def _connect_clicked(self) -> None:
        host = self.host_edit.text().strip() or "127.0.0.1"
        port = int(self.port_spin.value())
        if self.client.connect(host, port):
            self.status_lbl.setText(f"Status: Conectat la {host}:{port}")
            self.status_lbl.setStyleSheet("font-weight:600; color:#080;")
            self.connect_btn.setEnabled(False)
            self.disconnect_btn.setEnabled(True)
            self._log(f"Connect OK -> {host}:{port}")
            self.send_now()
        else:
            self.status_lbl.setText("Status: Eroare conectare")
            self.status_lbl.setStyleSheet("font-weight:600; color:#a00;")
            self._log(f"Connect FAILED -> {host}:{port}")

    def _disconnect_clicked(self) -> None:
        self.client.disconnect()
        self.status_lbl.setText("Status: Deconectat")
        self.status_lbl.setStyleSheet("font-weight:600; color:#a00;")
        self.connect_btn.setEnabled(True)
        self.disconnect_btn.setEnabled(False)
        self._log("Disconnected")

    # ---------------- Comenzi continut ----------------
    def _cmd_load_image(self) -> None:
        path, _ = QFileDialog.getOpenFileName(
            self,
            "Alege o imagine",
            str(Path.cwd()),
            "Images (*.png *.jpg *.jpeg *.bmp *.tga *.gif);;All files (*.*)",
        )
        if path:
            self._send_cmd({"cmd": "loadImage", "path": path})

    def _cmd_set_folder(self) -> None:
        folder = QFileDialog.getExistingDirectory(self, "Alege folder", str(Path.cwd()))
        if folder:
            self._send_cmd({"cmd": "setImageFolder", "path": folder})

    # ---------------- Profiluri ----------------
    def _save_profile(self) -> None:
        payload = self._build_payload()
        payload["uiMode"] = self.mode_combo.currentData()

        path, _ = QFileDialog.getSaveFileName(
            self,
            "Save profile",
            str(Path.cwd() / "profile.json"),
            "JSON (*.json)",
        )
        if not path:
            return
        Path(path).write_text(json.dumps(payload, indent=2, ensure_ascii=False), encoding="utf-8")
        self._log(f"Profile saved: {path}")

    def _load_profile(self) -> None:
        path, _ = QFileDialog.getOpenFileName(self, "Load profile", str(Path.cwd()), "JSON (*.json)")
        if not path:
            return

        data = json.loads(Path(path).read_text(encoding="utf-8"))

        self._suppress = True
        try:
            mode = data.get("uiMode", "SINGLE")
            for i in range(self.mode_combo.count()):
                if self.mode_combo.itemData(i) == mode:
                    self.mode_combo.setCurrentIndex(i)
                    break

            eff = data.get("effect", "PASSTHROUGH")
            for i in range(self.effect_combo.count()):
                if self.effect_combo.itemData(i) == eff:
                    self.effect_combo.setCurrentIndex(i)
                    break

            L = data.get("left", {})
            R = data.get("right", {})

            self.left_sph.setValue(float(L.get("sph", 0.0)))
            self.left_cyl.setValue(float(L.get("cyl", 0.0)))
            self.left_axis.setValue(float(L.get("axis", 0.0)))
            self.left_add.setValue(float(L.get("add", 0.0)))

            self.right_sph.setValue(float(R.get("sph", 0.0)))
            self.right_cyl.setValue(float(R.get("cyl", 0.0)))
            self.right_axis.setValue(float(R.get("axis", 0.0)))
            self.right_add.setValue(float(R.get("add", 0.0)))

            if "colorBlindType" in data:
                idx = self.cb_type.findData(int(data.get("colorBlindType", -1)))
                if idx != -1:
                    self.cb_type.setCurrentIndex(idx)

            if int(self.cb_type.currentData()) < 0:
                self.cb_severity.setValue(0)
            else:
                if "colorBlindSeverity" in data:
                    self.cb_severity.setValue(int(round(float(data.get("colorBlindSeverity", 1.0)) * 100.0)))

            S = data.get("strabismus", {})
            self.strab_mix.setValue(int(round(float(S.get("mix", 0.5)) * 100.0)))
            self.prism_x.setValue(float(S.get("prismX", 0.0)))
            self.prism_y.setValue(float(S.get("prismY", 0.0)))
            self.prism_scale.setValue(float(S.get("prismScalePx", 4.0)))

            PZ = data.get("presbyopiaZones", {})
            self.near_zone_bottom.setValue(float(PZ.get("nearBottom", 0.15)))
            self.near_zone_top.setValue(float(PZ.get("nearTop", 0.65)))
            self.transition_width.setValue(float(PZ.get("transitionWidth", 0.20)))
            idx = self.presbyopia_model.findData(int(data.get("presbyopiaModel", 0)))
            if idx != -1:
                self.presbyopia_model.setCurrentIndex(idx)

            if "cataractSeverity" in data:
                self.cataract.setValue(int(round(float(data.get("cataractSeverity", 0.0)) * 100.0)))
            if "glaucomaSeverity" in data:
                self.glaucoma.setValue(int(round(float(data.get("glaucomaSeverity", 0.0)) * 100.0)))

            M = data.get("macularAid", {})
            self.mac_contrast.setValue(float(M.get("contrast", 1.2)))
            self.mac_sharpen.setValue(float(M.get("sharpen", 1.0)))
            self.mac_edge.setValue(float(M.get("edge", 1.0)))
            self.mac_gamma.setValue(float(M.get("gamma", 1.0)))
            self.mac_saturation.setValue(float(M.get("saturation", 1.0)))
            self.mac_over_rx.setChecked(bool(M.get("enable", True)))
        finally:
            self._suppress = False

        self._update_enabled_controls()
        self._update_rx_label(force=True)
        self._schedule_send(force=True)
        self._log(f"Profile loaded: {path}")

    # ---------------- Reset / Reload ----------------
    def _reset_all(self) -> None:
        self._suppress = True
        try:
            self.mode_combo.setCurrentIndex(0)
            self.effect_combo.setCurrentIndex(0)

            for sb in (
                self.left_sph,
                self.right_sph,
                self.left_cyl,
                self.right_cyl,
                self.left_axis,
                self.right_axis,
                self.left_add,
                self.right_add,
            ):
                sb.setValue(0.0)

            idx_none = self.cb_type.findData(-1)
            if idx_none != -1:
                self.cb_type.setCurrentIndex(idx_none)
            self.cb_severity.setValue(0)

            self.strab_mix.setValue(50)
            self.prism_x.setValue(0.0)
            self.prism_y.setValue(0.0)
            self.prism_scale.setValue(4.0)

            self.near_zone_bottom.setValue(0.15)
            self.near_zone_top.setValue(0.65)
            self.transition_width.setValue(0.20)
            self.presbyopia_model.setCurrentIndex(0)

            self.cataract.setValue(0)
            self.glaucoma.setValue(0)

            self.mac_over_rx.setChecked(True)
            self.mac_contrast.setValue(1.2)
            self.mac_gamma.setValue(1.0)
            self.mac_sharpen.setValue(1.0)
            self.mac_edge.setValue(1.0)
            self.mac_saturation.setValue(1.0)
        finally:
            self._suppress = False

        self._update_enabled_controls()
        self._update_rx_label(force=True)
        self._schedule_send(force=True)
        self._log("Reset all")

        prev = self.auto_send_after_cmd_cb.isChecked()
        self.auto_send_after_cmd_cb.setChecked(False)
        self._send_cmd({"cmd": "setTestPattern"})
        self.auto_send_after_cmd_cb.setChecked(prev)
        self.send_now()

    def _reset_params_only(self, *, send: bool = True) -> None:
        self._suppress = True
        try:
            self.mode_combo.setCurrentIndex(0)
            self.effect_combo.setCurrentIndex(0)

            for sb in (
                self.left_sph,
                self.right_sph,
                self.left_cyl,
                self.right_cyl,
                self.left_axis,
                self.right_axis,
                self.left_add,
                self.right_add,
            ):
                sb.setValue(0.0)

            idx_none = self.cb_type.findData(-1)
            if idx_none != -1:
                self.cb_type.setCurrentIndex(idx_none)
            self.cb_severity.setValue(0)

            self.strab_mix.setValue(50)
            self.prism_x.setValue(0.0)
            self.prism_y.setValue(0.0)
            self.prism_scale.setValue(4.0)

            self.near_zone_bottom.setValue(0.15)
            self.near_zone_top.setValue(0.65)
            self.transition_width.setValue(0.20)
            self.presbyopia_model.setCurrentIndex(0)

            self.cataract.setValue(0)
            self.glaucoma.setValue(0)

            self.mac_over_rx.setChecked(True)
            self.mac_contrast.setValue(1.2)
            self.mac_gamma.setValue(1.0)
            self.mac_sharpen.setValue(1.0)
            self.mac_edge.setValue(1.0)
            self.mac_saturation.setValue(1.0)
        finally:
            self._suppress = False

        self._update_enabled_controls()
        self._update_rx_label(force=True)
        self._schedule_send(force=True)
        self._log("Reset params only")

        if send:
            self.send_now()

    def _cmd_reload(self) -> None:
        prev = self.auto_send_after_cmd_cb.isChecked()
        self.auto_send_after_cmd_cb.setChecked(False)
        try:
            self._reset_params_only(send=False)
            self._send_cmd({"cmd": "reload", "resetParams": True})
            self.send_now()
        finally:
            self.auto_send_after_cmd_cb.setChecked(prev)

    def _apply_style(self) -> None:
        self.setStyleSheet(
            """
            QGroupBox { font-weight: 600; margin-top: 10px; }
            QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }
            QLabel { font-size: 12px; }
            QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox { font-size: 12px; }
            QPushButton { padding: 6px 10px; }
            """
        )

def main() -> None:
    app = QApplication([])
    w = VisionUi()
    w.show()
    app.exec()

if __name__ == "__main__":
    main()