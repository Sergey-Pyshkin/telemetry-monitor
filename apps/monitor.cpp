#include "telemetry/receiver.hpp"

#include <QApplication>
#include <QColor>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSizePolicy>
#include <QSpinBox>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>

namespace {

constexpr std::size_t history_size = 90;

const auto empty_value = QStringLiteral("—");
const QLocale display_locale{QLocale::Russian, QLocale::Russia};

QString format_number(double value, int decimal_places)
{
    const double magnitude = std::abs(value);
    if (magnitude >= 100'000.0 || (magnitude > 0.0 && magnitude < 0.001)) {
        return display_locale.toString(value, 'g', 4);
    }
    return display_locale.toString(value, 'f', decimal_places);
}

QString format_uptime(std::uint64_t uptime_ms)
{
    const auto seconds = uptime_ms / 1000;
    const auto minutes = seconds / 60;
    const auto hours = minutes / 60;
    const auto days = hours / 24;
    const auto clock = QStringLiteral("%1:%2:%3")
        .arg(static_cast<qulonglong>(hours % 24), 2, 10, QLatin1Char('0'))
        .arg(static_cast<qulonglong>(minutes % 60), 2, 10, QLatin1Char('0'))
        .arg(static_cast<qulonglong>(seconds % 60), 2, 10, QLatin1Char('0'));
    if (days == 0) {
        return clock;
    }
    return QStringLiteral("%1 дн. %2").arg(static_cast<qulonglong>(days)).arg(clock);
}

class TemperatureChart final : public QWidget {
public:
    explicit TemperatureChart(QWidget* parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(145);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setAccessibleName(QStringLiteral("График температуры"));
    }

    void add_reading(double celsius)
    {
        if (readings_.size() == history_size) {
            readings_.pop_front();
        }
        readings_.push_back(celsius);
        update();
    }

    void clear()
    {
        readings_.clear();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(QStringLiteral("#9aabc5")));
        if (readings_.empty()) {
            painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("Ожидание измерений"));
            return;
        }

        const auto [minimum, maximum] = std::minmax_element(readings_.begin(), readings_.end());
        const QString high_label = format_number(*maximum, 1);
        const QString low_label = format_number(*minimum, 1);

        const qreal label_width = std::max(painter.fontMetrics().horizontalAdvance(high_label),
                                            painter.fontMetrics().horizontalAdvance(low_label));
        const QRectF plot = QRectF(rect()).adjusted(label_width + 16.0, 14.0, -11.0, -14.0);
        const QPointF top_left = plot.topLeft();
        const QPointF bottom_left = plot.bottomLeft();
        const qreal high_label_y = *minimum == *maximum ? plot.center().y() : plot.top();
        painter.drawText(QRectF(0.0, high_label_y - 10.0, label_width, 20.0),
                         Qt::AlignRight | Qt::AlignVCenter, high_label);
        if (*minimum != *maximum) {
            painter.drawText(QRectF(0.0, plot.bottom() - 10.0, label_width, 20.0),
                             Qt::AlignRight | Qt::AlignVCenter, low_label);
        }

        painter.setPen(QColor(QStringLiteral("#30405b")));
        painter.drawLine(top_left, plot.topRight());
        painter.drawLine(bottom_left, plot.bottomRight());
        painter.drawLine(QPointF(plot.left(), plot.center().y()),
                         QPointF(plot.right(), plot.center().y()));

        // Normalize before subtraction so valid finite values cannot overflow the range.
        const double scale = std::max({1.0, std::abs(*minimum), std::abs(*maximum)});
        const double low = *minimum / scale;
        const double span = *maximum / scale - low;
        const double intervals = static_cast<double>(std::max<std::size_t>(readings_.size() - 1, 1));
        const double first_x = readings_.size() == 1 ? plot.center().x() : plot.left();

        QPainterPath line;
        QPointF last_point;
        for (std::size_t i = 0; i < readings_.size(); ++i) {
            const double ratio = span == 0.0 ? 0.5 : (readings_[i] / scale - low) / span;
            last_point = QPointF(first_x + static_cast<double>(i) * plot.width() / intervals,
                                 plot.bottom() - ratio * plot.height());
            if (i == 0) {
                line.moveTo(last_point);
            } else {
                line.lineTo(last_point);
            }
        }

        const QColor line_color(QStringLiteral("#68d9bc"));
        painter.setPen(QPen(line_color, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(line);
        painter.setPen(Qt::NoPen);
        painter.setBrush(line_color);
        painter.drawEllipse(last_point, 3.5, 3.5);
    }

private:
    std::deque<double> readings_;
};

QLabel* make_label(const QString& text, const QString& role, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setObjectName(role);
    return label;
}

QFrame* make_panel(QWidget* parent)
{
    auto* frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("panel"));
    return frame;
}

class MonitorWindow final : public QMainWindow {
public:
    MonitorWindow()
    {
        setWindowTitle(QStringLiteral("Монитор телеметрии"));
        resize(760, 640);
        setMinimumSize(590, 550);

        auto* content = new QWidget(this);
        content->setObjectName(QStringLiteral("telemetryRoot"));
        setCentralWidget(content);

        auto* layout = new QVBoxLayout(content);
        layout->setContentsMargins(22, 20, 22, 20);
        layout->setSpacing(12);
        layout->addWidget(make_label(QStringLiteral("Монитор телеметрии"), QStringLiteral("title"), content));
        layout->addWidget(make_connection_panel(content));

        auto* metrics = new QHBoxLayout;
        metrics->setSpacing(12);
        metrics->addWidget(make_metric(QStringLiteral("Температура"), temperature_, content));
        metrics->addWidget(make_metric(QStringLiteral("Напряжение"), voltage_, content));
        layout->addLayout(metrics);

        auto* chart_panel = make_panel(content);
        auto* chart_layout = new QVBoxLayout(chart_panel);
        chart_layout->setContentsMargins(14, 10, 14, 10);
        chart_layout->setSpacing(3);
        chart_layout->addWidget(make_label(QStringLiteral("История температуры, °C"),
                                            QStringLiteral("sectionTitle"), chart_panel));
        auto* chart_description = make_label(QStringLiteral("Последние 90 обновлений"),
                                             QStringLiteral("caption"), chart_panel);
        chart_description->setToolTip(QStringLiteral("График использует последнее измерение при каждом обновлении окна."));
        chart_layout->addWidget(chart_description);
        chart_ = new TemperatureChart(chart_panel);
        chart_layout->addWidget(chart_);
        layout->addWidget(chart_panel, 1);
        layout->addWidget(make_details_panel(content));

        connect(start_button_, &QPushButton::clicked, this, [this] { start_receiving(); });
        connect(stop_button_, &QPushButton::clicked, this, [this] { stop_receiving(); });
        connect(address_, &QLineEdit::returnPressed, this, [this] { start_receiving(); });
        connect(&refresh_timer_, &QTimer::timeout, this, [this] { refresh(); });
        refresh_timer_.setInterval(200);
        update_controls();
    }

private:
    QWidget* make_connection_panel(QWidget* parent)
    {
        auto* panel = make_panel(parent);
        auto* layout = new QVBoxLayout(panel);
        layout->setContentsMargins(14, 10, 14, 10);
        layout->setSpacing(8);

        auto* controls = new QHBoxLayout;

        auto* address_label = make_label(QStringLiteral("&Адрес IPv4"), {}, panel);
        address_ = new QLineEdit(QStringLiteral("127.0.0.1"), panel);
        address_->setAccessibleName(QStringLiteral("Адрес IPv4"));
        address_->setPlaceholderText(QStringLiteral("127.0.0.1"));
        address_->setToolTip(QStringLiteral("Укажите 0.0.0.0 для приёма на всех интерфейсах IPv4."));
        address_label->setTextFormat(Qt::AutoText);
        address_label->setBuddy(address_);
        controls->addWidget(address_label);
        controls->addWidget(address_, 1);

        auto* port_label = make_label(QStringLiteral("&UDP-порт"), {}, panel);
        port_ = new QSpinBox(panel);
        port_->setAccessibleName(QStringLiteral("UDP-порт"));
        port_->setRange(1, 65'535);
        port_->setValue(45'454);
        port_label->setTextFormat(Qt::AutoText);
        port_label->setBuddy(port_);
        controls->addWidget(port_label);
        controls->addWidget(port_);

        start_button_ = new QPushButton(QStringLiteral("Запустить"), panel);
        start_button_->setObjectName(QStringLiteral("startButton"));
        stop_button_ = new QPushButton(QStringLiteral("Остановить"), panel);
        controls->addWidget(start_button_);
        controls->addWidget(stop_button_);
        layout->addLayout(controls);

        status_ = make_label(QStringLiteral("Приём остановлен"), QStringLiteral("status"), panel);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        return panel;
    }

    QWidget* make_metric(const QString& name, QLabel*& value, QWidget* parent)
    {
        auto* panel = make_panel(parent);
        auto* layout = new QVBoxLayout(panel);
        layout->setContentsMargins(14, 9, 14, 9);
        layout->setSpacing(2);
        layout->addWidget(make_label(name, QStringLiteral("caption"), panel));
        value = make_label(empty_value, QStringLiteral("metric"), panel);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(value);
        return panel;
    }

    QWidget* make_details_panel(QWidget* parent)
    {
        auto* panel = make_panel(parent);
        auto* layout = new QHBoxLayout(panel);
        layout->setContentsMargins(14, 10, 14, 10);
        layout->setSpacing(26);

        auto* sample_details = new QFormLayout;
        sample_details->setHorizontalSpacing(12);
        sequence_ = make_label(empty_value, QStringLiteral("detailValue"), panel);
        uptime_ = make_label(empty_value, QStringLiteral("detailValue"), panel);
        sample_details->addRow(QStringLiteral("Номер пакета"), sequence_);
        sample_details->addRow(QStringLiteral("Время работы"), uptime_);
        layout->addLayout(sample_details, 1);

        auto* packet_counts = new QFormLayout;
        packet_counts->setHorizontalSpacing(12);
        accepted_ = make_label(QStringLiteral("0"), QStringLiteral("detailValue"), panel);
        rejected_ = make_label(QStringLiteral("0"), QStringLiteral("detailValue"), panel);
        dropped_ = make_label(QStringLiteral("0"), QStringLiteral("detailValue"), panel);
        packet_counts->addRow(QStringLiteral("Принято"), accepted_);
        packet_counts->addRow(QStringLiteral("Некорректных"), rejected_);
        auto* dropped_label = make_label(QStringLiteral("Пропуски ≈"), {}, panel);
        const auto dropped_tooltip = QStringLiteral("Оценка по разрывам в номерах пакетов. "
                                                     "Переупорядочивание UDP-пакетов влияет на оценку.");
        dropped_label->setToolTip(dropped_tooltip);
        dropped_->setToolTip(dropped_tooltip);
        packet_counts->addRow(dropped_label, dropped_);
        layout->addLayout(packet_counts, 1);
        return panel;
    }

    void update_controls()
    {
        const bool receiving = static_cast<bool>(receiver_);
        address_->setEnabled(!receiving);
        port_->setEnabled(!receiving);
        start_button_->setEnabled(!receiving);
        stop_button_->setEnabled(receiving);
    }

    void set_status(const QString& text, const QString& color)
    {
        if (status_->text() == text) {
            return;
        }
        status_->setText(text);
        status_->setStyleSheet(QStringLiteral("color: %1;").arg(color));
    }

    void start_receiving()
    {
        if (receiver_) {
            return;
        }
        const auto local_address = address_->text().trimmed().toStdString();
        const auto local_port = static_cast<std::uint16_t>(port_->value());
        try {
            receiver_ = std::make_unique<telemetry::Receiver>(local_port, local_address);
        } catch (const std::exception& error) {
            set_status(QStringLiteral("Не удалось начать приём. %1").arg(QString::fromUtf8(error.what())),
                       QStringLiteral("#ffaaa9"));
            return;
        }

        previous_accepted_ = 0;
        last_measurement_.invalidate();
        chart_->clear();
        temperature_->setText(empty_value);
        voltage_->setText(empty_value);
        sequence_->setText(empty_value);
        uptime_->setText(empty_value);
        update_controls();
        refresh_timer_.start();
        refresh();
    }

    void stop_receiving()
    {
        refresh_timer_.stop();
        receiver_.reset();
        update_controls();
        set_status(QStringLiteral("Приём остановлен"), QStringLiteral("#a5b6d1"));
    }

    void refresh()
    {
        const auto snapshot = receiver_->snapshot();
        accepted_->setText(QString::number(static_cast<qulonglong>(snapshot.accepted)));
        rejected_->setText(QString::number(static_cast<qulonglong>(snapshot.rejected)));
        dropped_->setText(QString::number(static_cast<qulonglong>(snapshot.dropped)));

        if (snapshot.latest && previous_accepted_ != snapshot.accepted) {
            const auto& reading = *snapshot.latest;
            temperature_->setText(QStringLiteral("%1 °C").arg(format_number(reading.temperature_c, 1)));
            voltage_->setText(QStringLiteral("%1 В").arg(format_number(reading.voltage_v, 3)));
            sequence_->setText(QString::number(reading.sequence));
            uptime_->setText(format_uptime(reading.uptime_ms));
            chart_->add_reading(reading.temperature_c);
            previous_accepted_ = snapshot.accepted;
            last_measurement_.start();
        }

        if (!snapshot.error.empty()) {
            set_status(QStringLiteral("Ошибка приёма. %1").arg(QString::fromUtf8(snapshot.error.c_str())),
                       QStringLiteral("#ffaaa9"));
            refresh_timer_.stop();
            receiver_.reset();
            update_controls();
            return;
        }

        if (!last_measurement_.isValid()) {
            set_status(QStringLiteral("Ожидание UDP-пакетов на %1:%2")
                           .arg(address_->text().trimmed())
                           .arg(receiver_->local_port()),
                       QStringLiteral("#a5b6d1"));
        } else if (last_measurement_.elapsed() >= 3000) {
            set_status(QStringLiteral("Новые данные не поступают"), QStringLiteral("#f4ca7a"));
        } else {
            set_status(QStringLiteral("Идёт приём UDP-пакетов"), QStringLiteral("#68d9bc"));
        }
    }

    QLineEdit* address_{};
    QSpinBox* port_{};
    QPushButton* start_button_{};
    QPushButton* stop_button_{};
    QLabel* status_{};
    QLabel* temperature_{};
    QLabel* voltage_{};
    QLabel* sequence_{};
    QLabel* uptime_{};
    QLabel* accepted_{};
    QLabel* rejected_{};
    QLabel* dropped_{};
    TemperatureChart* chart_{};
    QElapsedTimer last_measurement_;
    std::uint64_t previous_accepted_{};
    std::unique_ptr<telemetry::Receiver> receiver_;
    QTimer refresh_timer_;
};

void configure_application(QApplication& app)
{
    app.setApplicationName(QStringLiteral("Telemetry Monitor"));
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(QStringLiteral(R"(
        QWidget#telemetryRoot { background-color: #111b2d; }
        QFrame#panel { background-color: #1b2941; border: 1px solid #33455f; border-radius: 9px; }
        QLabel { color: #e0e9f5; }
        QLabel#title { color: #f2f7ff; font-size: 24px; font-weight: bold; padding-bottom: 3px; }
        QLabel#caption, QLabel#status { color: #a5b6d1; }
        QLabel#sectionTitle, QLabel#detailValue { font-weight: bold; }
        QLabel#metric { color: #eaf7ff; font-size: 29px; font-weight: bold; }
        QLineEdit, QSpinBox {
            background-color: #111b2d;
            color: #f2f7ff;
            border: 1px solid #4b607e;
            border-radius: 5px;
            min-height: 24px;
            padding: 2px 5px;
            selection-background-color: #426c9a;
        }
        QLineEdit:focus, QSpinBox:focus, QPushButton:focus { border: 1px solid #85e2cc; }
        QPushButton {
            background-color: #263b57;
            color: #f2f7ff;
            border: 1px solid #4b607e;
            border-radius: 5px;
            min-height: 24px;
            padding: 2px 9px;
        }
        QPushButton:hover { background-color: #354e71; }
        QPushButton:pressed { background-color: #1b2941; }
        QPushButton#startButton { background-color: #68d9bc; color: #102620; font-weight: bold; }
        QPushButton#startButton:hover { background-color: #8de7d0; }
        QPushButton#startButton:pressed { background-color: #50bea3; }
        QPushButton:disabled, QPushButton#startButton:disabled, QLineEdit:disabled, QSpinBox:disabled {
            background-color: #202e45;
            color: #9aabc5;
        }
    )"));
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    configure_application(app);
    MonitorWindow window;
    window.show();
    return app.exec();
}
