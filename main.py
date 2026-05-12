import sys
import time

# Проверка наличия необходимых библиотек
try:
    import serial
    import serial.tools.list_ports
except ImportError:
    print("Ошибка: Библиотека 'pyserial' не установлена")
    print("Установите её командой: pip install pyserial")
    sys.exit(1)

try:
    from PyQt6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
        QLabel, QPushButton, QComboBox, QFrame
    )
    from PyQt6.QtCore import QTimer, Qt, pyqtSignal, QThread
    from PyQt6.QtGui import QFont
except ImportError:
    print("Ошибка: Библиотека 'PyQt6' не установлена")
    print("Установите её командой: pip install PyQt6")
    sys.exit(1)


class SensorWidget(QFrame):
    """Виджет для отображения одного датчика"""
    def __init__(self, sensor_name, unit="°C", parent=None):
        super().__init__(parent)
        self.sensor_name = sensor_name
        self.unit = unit
        self.is_connected = False
        self.temperature = 0.0
        self.last_update_time = 0
        
        self.setFrameStyle(QFrame.Shape.Box | QFrame.Shadow.Raised)
        self.setLineWidth(2)
        
        # Настройка внешнего вида
        self.setMinimumSize(200, 120)
        self.setMaximumSize(250, 140)
        
        # Основной layout
        layout = QVBoxLayout()
        
        # Название датчика
        self.name_label = QLabel(sensor_name)
        self.name_label.setFont(QFont("Arial", 12, QFont.Weight.Bold))
        self.name_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        
        # Значение температуры
        self.value_label = QLabel("---")
        self.value_label.setFont(QFont("Arial", 28, QFont.Weight.Bold))
        self.value_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        
        layout.addWidget(self.name_label)
        layout.addWidget(self.value_label)
        
        self.setLayout(layout)
        
        # Обновляем цвет фона
        self.update_color()
    
    def format_temperature(self, temp_value):
        """Форматирование температуры с знаком + для положительных значений"""
        if temp_value > 0:
            return f"+{temp_value:.3f}°C"
        elif temp_value < 0:
            return f"{temp_value:.3f}°C"
        else:
            return "0.00°C"
    
    def update_temperature(self, temp_value):
        """Обновить температуру датчика"""
        self.temperature = temp_value
        self.last_update_time = time.time()
        
        # Для DS18B20: 0 градусов означает отключение
        if self.sensor_name == "DS18B20" and temp_value == 0.0:
            self.is_connected = False
            self.value_label.setText("---")
        else:
            self.is_connected = True
            self.value_label.setText(self.format_temperature(temp_value))
            
        self.update_color()
    
    def set_disconnected(self):
        """Установить датчик как отключённый"""
        self.is_connected = False
        self.value_label.setText("---")
        self.update_color()
    
    def check_timeout(self, timeout_ms=5000):
        """Проверить, не истёк ли таймаут датчика"""
        if self.is_connected:
            current_time = time.time()
            elapsed_ms = (current_time - self.last_update_time) * 1000
            if elapsed_ms > timeout_ms:
                self.set_disconnected()
                return True
        return False
    
    def update_color(self):
        """Обновить цвет фона в зависимости от состояния подключения"""
        if self.is_connected:
            # Датчик подключён - зелёный
            self.setStyleSheet("""
                QFrame {
                    background-color: #2E7D32;
                    border: 2px solid #4CAF50;
                    border-radius: 10px;
                    color: white;
                }
                QLabel {
                    color: white;
                }
            """)
        else:
            # Датчик НЕ подключён - красный
            self.setStyleSheet("""
                QFrame {
                    background-color: #C62828;
                    border: 2px solid #EF5350;
                    border-radius: 10px;
                    color: white;
                }
                QLabel {
                    color: white;
                }
            """)


class SerialThread(QThread):
    """Поток для чтения данных из последовательного порта"""
    data_received = pyqtSignal(str)
    
    def __init__(self, port, baudrate=9600):
        super().__init__()
        self.port = port
        self.baudrate = baudrate
        self.serial_connection = None
        self.running = False
    
    def run(self):
        """Запуск потока чтения"""
        try:
            self.serial_connection = serial.Serial(
                port=self.port,
                baudrate=self.baudrate,
                timeout=1
            )
            self.running = True
            
            while self.running:
                if self.serial_connection and self.serial_connection.is_open:
                    line = self.serial_connection.readline().decode('utf-8', errors='ignore').strip()
                    if line and line.startswith("<") and line.endswith(">"):
                        self.data_received.emit(line)
                self.msleep(100)
                
        except Exception:
            pass
        finally:
            if self.serial_connection and self.serial_connection.is_open:
                self.serial_connection.close()
    
    def stop(self):
        """Остановка потока"""
        self.running = False
        if self.serial_connection and self.serial_connection.is_open:
            self.serial_connection.close()
        self.quit()
        self.wait()


class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.serial_thread = None
        self.is_connected = False
        
        self.setWindowTitle("STM32 Temperature Monitor")
        self.setGeometry(100, 100, 800, 200)
        
        # Центральный виджет
        central_widget = QWidget()
        self.setCentralWidget(central_widget)
        
        # Основной layout
        main_layout = QVBoxLayout()
        central_widget.setLayout(main_layout)
        
        # ========== Верхняя панель управления ==========
        control_panel = QWidget()
        control_layout = QHBoxLayout()
        control_panel.setLayout(control_layout)
        
        # Выбор COM-порта
        control_layout.addWidget(QLabel("COM Port:"))
        self.com_port_combo = QComboBox()
        control_layout.addWidget(self.com_port_combo)
        
        # Кнопка обновления списка портов
        self.refresh_btn = QPushButton("Refresh")
        control_layout.addWidget(self.refresh_btn)
        
        # Кнопка подключения
        self.connect_btn = QPushButton("Connect")
        self.connect_btn.setMinimumWidth(100)
        control_layout.addWidget(self.connect_btn)
        
        # Статус подключения
        self.status_label = QLabel("Disconnected")
        self.status_label.setStyleSheet("color: red; font-weight: bold;")
        control_layout.addWidget(self.status_label)
        
        control_layout.addStretch()
        
        main_layout.addWidget(control_panel)
        
        # ========== Контейнер для датчиков ==========
        sensors_container = QWidget()
        sensors_layout = QHBoxLayout()
        sensors_container.setLayout(sensors_layout)
        
        # Создаём виджеты для трёх датчиков
        self.sensor_tmp36 = SensorWidget("TMP36", "°C")
        self.sensor_lm75a = SensorWidget("LM75A", "°C")
        self.sensor_ds18b20 = SensorWidget("DS18B20", "°C")
        
        sensors_layout.addWidget(self.sensor_tmp36)
        sensors_layout.addWidget(self.sensor_lm75a)
        sensors_layout.addWidget(self.sensor_ds18b20)
        sensors_layout.addStretch()
        
        main_layout.addWidget(sensors_container)
        
        # ========== Подключаем сигналы ==========
        self.refresh_btn.clicked.connect(self.refresh_com_ports)
        self.connect_btn.clicked.connect(self.toggle_connection)
        
        # Таймер для проверки состояния датчиков
        self.sensor_timeout_timer = QTimer()
        self.sensor_timeout_timer.timeout.connect(self.check_sensor_timeout)
        self.sensor_timeout_timer.start(1000)
        
        # Обновляем список портов
        self.refresh_com_ports()
    
    def refresh_com_ports(self):
        """Обновить список доступных COM-портов"""
        self.com_port_combo.clear()
        ports = serial.tools.list_ports.comports()
        
        if not ports:
            self.com_port_combo.addItem("No ports found")
            self.com_port_combo.setEnabled(False)
            self.connect_btn.setEnabled(False)
        else:
            for port in ports:
                self.com_port_combo.addItem(f"{port.device}")
            self.com_port_combo.setEnabled(True)
            self.connect_btn.setEnabled(True)
    
    def toggle_connection(self):
        """Подключиться или отключиться от COM-порта"""
        if not self.is_connected:
            port_str = self.com_port_combo.currentText()
            if port_str and "No ports" not in port_str:
                self.connect_to_port(port_str)
        else:
            self.disconnect_from_port()
    
    def connect_to_port(self, port_name):
        """Подключение к COM-порту"""
        try:
            self.serial_thread = SerialThread(port_name, 9600)
            self.serial_thread.data_received.connect(self.process_serial_data)
            self.serial_thread.start()
            
            self.is_connected = True
            self.connect_btn.setText("Disconnect")
            self.status_label.setText("Connected")
            self.status_label.setStyleSheet("color: green; font-weight: bold;")
            
        except Exception as e:
            pass
    
    def disconnect_from_port(self):
        """Отключение от COM-порта"""
        if self.serial_thread:
            self.serial_thread.stop()
            self.serial_thread = None
        
        self.is_connected = False
        self.connect_btn.setText("Connect")
        self.status_label.setText("Disconnected")
        self.status_label.setStyleSheet("color: red; font-weight: bold;")
        
        # Отключаем все датчики
        self.sensor_tmp36.set_disconnected()
        self.sensor_lm75a.set_disconnected()
        self.sensor_ds18b20.set_disconnected()
    
    def process_serial_data(self, data):
        """Обработка данных из последовательного порта"""
        try:
            if data.startswith("<") and data.endswith(">"):
                content = data[1:-1]
                parts = content.split(",")
                
                if len(parts) == 2:
                    sensor_name = parts[0]
                    temp_value = float(parts[1])
                    
                    # Обновляем соответствующий датчик
                    if sensor_name == "TMP36":
                        self.sensor_tmp36.update_temperature(temp_value)
                    elif sensor_name == "LM75A":
                        self.sensor_lm75a.update_temperature(temp_value)
                    elif sensor_name == "DS18B20":
                        self.sensor_ds18b20.update_temperature(temp_value)
                        
        except Exception:
            pass
    
    def check_sensor_timeout(self):
        """Проверка таймаута датчиков"""
        if self.is_connected:
            self.sensor_tmp36.check_timeout(5000)
            self.sensor_lm75a.check_timeout(5000)
            self.sensor_ds18b20.check_timeout(5000)
    
    def closeEvent(self, event):
        """Обработка закрытия окна"""
        if self.serial_thread:
            self.serial_thread.stop()
        event.accept()


def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    
    window = MainWindow()
    window.show()
    
    sys.exit(app.exec())


if __name__ == "__main__":
    main()