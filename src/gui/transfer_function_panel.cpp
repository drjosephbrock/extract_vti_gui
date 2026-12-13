#include "gui/transfer_function_panel.h"

#include "app/colormaps.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kBins = 64;
constexpr double kHandle = 5.0;

} // namespace

// ---------------------------------------------------------------------------------------------
// OpacityCurve

OpacityCurve::OpacityCurve(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("opacityCurve"));
    setFocusPolicy(Qt::ClickFocus);
    setMouseTracking(true);
    setMinimumHeight(110);
}

void OpacityCurve::setFunction(const TransferFunction& tf)
{
    m_tf = tf;
    update();
}

void OpacityCurve::setHistogram(std::vector<double> counts)
{
    m_histogram = std::move(counts);
    update();
}

QRectF OpacityCurve::plot() const
{
    return QRectF(rect()).adjusted(kHandle + 1, kHandle + 1, -kHandle - 1, -kHandle - 1);
}

QPointF OpacityCurve::toScreen(const QPointF& p) const
{
    const QRectF r = plot();
    return {r.left() + p.x() * r.width(), r.bottom() - p.y() * r.height()};
}

QPointF OpacityCurve::fromScreen(const QPointF& s) const
{
    const QRectF r = plot();
    return {std::clamp((s.x() - r.left()) / r.width(), 0.0, 1.0), std::clamp((r.bottom() - s.y()) / r.height(), 0.0, 1.0)};
}

int OpacityCurve::pointAt(const QPointF& s) const
{
    for (int i = 0; i < static_cast<int>(m_tf.opacity.size()); ++i)
        if (QLineF(toScreen(m_tf.opacity[static_cast<size_t>(i)]), s).length() <= kHandle + 2)
            return i;
    return -1;
}

void OpacityCurve::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = plot();

    // The colour map as the background, faded so the curve stays readable.
    QLinearGradient gradient(r.topLeft(), r.topRight());
    for (int i = 0; i <= 16; ++i) {
        QColor c = colormaps::colorAt(m_tf.preset, i / 16.0);
        c.setAlphaF(0.55f);
        gradient.setColorAt(i / 16.0, c);
    }
    p.fillRect(r, gradient);

    // Histogram (log counts), grey bars from the bottom.
    if (!m_histogram.empty()) {
        const double top = std::log1p(*std::max_element(m_histogram.begin(), m_histogram.end()));
        const double w = r.width() / double(m_histogram.size());
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(40, 40, 40, 70));
        for (size_t i = 0; i < m_histogram.size(); ++i) {
            const double h = top > 0 ? std::log1p(m_histogram[i]) / top * r.height() : 0.0;
            p.drawRect(QRectF(r.left() + double(i) * w, r.bottom() - h, w, h));
        }
    }

    // The curve, filled below.
    QPainterPath path(toScreen({0.0, 0.0}));
    for (const QPointF& pt : m_tf.opacity)
        path.lineTo(toScreen(pt));
    path.lineTo(toScreen({1.0, 0.0}));
    p.setBrush(QColor(255, 255, 255, 60));
    p.setPen(QPen(QColor(20, 20, 20), 1.5));
    p.drawPath(path);
    for (int i = 0; i < static_cast<int>(m_tf.opacity.size()); ++i) {
        p.setBrush(i == m_current ? QColor(255, 215, 0) : QColor(255, 255, 255));
        p.drawEllipse(toScreen(m_tf.opacity[static_cast<size_t>(i)]), kHandle, kHandle);
    }
    p.setPen(palette().color(QPalette::Mid));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
}

void OpacityCurve::mousePressEvent(QMouseEvent* e)
{
    const QPointF s = e->position();
    int i = pointAt(s);
    std::vector<QPointF>& pts = m_tf.opacity;
    if (e->button() == Qt::RightButton) {
        if (i > 0 && i + 1 < static_cast<int>(pts.size())) {
            pts.erase(pts.begin() + i);
            m_current = -1;
            emit opacityEdited(pts, true);
            update();
        }
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    if (i < 0) {
        const QPointF v = fromScreen(s);
        const auto at = std::upper_bound(pts.begin(), pts.end(), v, [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });
        i = static_cast<int>(pts.insert(at, v) - pts.begin());
        emit opacityEdited(pts, false);
    }
    m_dragging = m_current = i;
    update();
}

void OpacityCurve::mouseMoveEvent(QMouseEvent* e)
{
    if (m_dragging < 0)
        return;
    std::vector<QPointF>& pts = m_tf.opacity;
    const size_t i = static_cast<size_t>(m_dragging);
    QPointF v = fromScreen(e->position());
    // End points keep their x; inner points stay between their neighbours.
    if (i == 0)
        v.setX(0.0);
    else if (i + 1 == pts.size())
        v.setX(1.0);
    else
        v.setX(std::clamp(v.x(), pts[i - 1].x() + 1e-4, pts[i + 1].x() - 1e-4));
    pts[i] = v;
    emit opacityEdited(pts, false);
    update();
}

void OpacityCurve::mouseReleaseEvent(QMouseEvent*)
{
    if (m_dragging >= 0)
        emit opacityEdited(m_tf.opacity, true);
    m_dragging = -1;
}

void OpacityCurve::keyPressEvent(QKeyEvent* e)
{
    std::vector<QPointF>& pts = m_tf.opacity;
    if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && m_current > 0 &&
        m_current + 1 < static_cast<int>(pts.size())) {
        pts.erase(pts.begin() + m_current);
        m_current = -1;
        emit opacityEdited(pts, true);
        update();
        return;
    }
    QWidget::keyPressEvent(e);
}

bool OpacityCurve::event(QEvent* e)
{
    if (e->type() == QEvent::ShortcutOverride) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

// ---------------------------------------------------------------------------------------------
// TransferFunctionPanel

TransferFunctionPanel::TransferFunctionPanel(Project* project, QWidget* parent)
    : QWidget(parent)
    , m_project(project)
{
    m_variable = new QLabel;
    QFont bold = m_variable->font();
    bold.setBold(true);
    m_variable->setFont(bold);
    m_preset = new QComboBox;
    m_preset->addItems(colormaps::names());
    m_auto = new QCheckBox(tr("Automatic"));
    m_auto->setToolTip(tr("The range of the coloured variable over every computed box"));
    m_log = new QCheckBox(tr("Log scale"));
    m_min = new QLineEdit;
    m_max = new QLineEdit;
    for (QLineEdit* e : {m_min, m_max})
        e->setValidator(new QDoubleValidator(e));
    m_curve = new OpacityCurve;
    m_scale = new QSlider(Qt::Horizontal);
    m_scale->setRange(-200, 200); // 10^(v/100): 0.01 .. 100
    m_scale->setToolTip(tr("Opacity scale: how quickly the volume becomes opaque"));

    auto* range = new QHBoxLayout;
    range->addWidget(m_min);
    range->addWidget(new QLabel(QStringLiteral("…")));
    range->addWidget(m_max);
    auto* flags = new QHBoxLayout;
    flags->addWidget(m_auto);
    flags->addWidget(m_log);
    flags->addStretch();
    auto* form = new QFormLayout;
    form->addRow(tr("Colours"), m_preset);
    form->addRow(tr("Range"), range);
    form->addRow(QString(), flags);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_variable);
    layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Opacity (volumes)")));
    layout->addWidget(m_curve, 1);
    auto* scale = new QFormLayout;
    scale->addRow(tr("Opacity scale"), m_scale);
    layout->addLayout(scale);

    connect(m_preset, &QComboBox::currentTextChanged, this, [this](const QString& name) {
        edit([&](TransferFunction& tf) { tf.preset = name; });
    });
    connect(m_auto, &QCheckBox::toggled, this, [this](bool on) { edit([&](TransferFunction& tf) { tf.autoRange = on; }); });
    connect(m_log, &QCheckBox::toggled, this, [this](bool on) { edit([&](TransferFunction& tf) { tf.log = on; }); });
    const auto typed = [this] {
        bool a = false, b = false;
        const double lo = m_min->text().toDouble(&a), hi = m_max->text().toDouble(&b);
        if (a && b && hi > lo)
            edit([&](TransferFunction& tf) {
                tf.autoRange = false;
                tf.min = lo;
                tf.max = hi;
            });
        else
            refresh();
    };
    connect(m_min, &QLineEdit::editingFinished, this, typed);
    connect(m_max, &QLineEdit::editingFinished, this, typed);
    connect(m_curve, &OpacityCurve::opacityEdited, this, [this](const std::vector<QPointF>& points, bool) {
        edit([&](TransferFunction& tf) { tf.opacity = points; });
    });
    connect(m_scale, &QSlider::valueChanged, this, [this](int v) {
        edit([&](TransferFunction& tf) { tf.opacityScale = std::pow(10.0, v / 100.0); });
    });

    connect(m_project, &Project::coloredVariableChanged, this, &TransferFunctionPanel::refresh);
    connect(m_project, &Project::transferFunctionChanged, this, [this](int) { refresh(); });
    connect(m_project, &Project::previewChanged, this, [this](int) { refresh(); });
    connect(m_project, &Project::datafileChanged, this, &TransferFunctionPanel::refresh);
    refresh();
}

void TransferFunctionPanel::edit(const std::function<void(TransferFunction&)>& change)
{
    if (m_refreshing || m_project->coloredVariable() < 0)
        return;
    TransferFunction tf = m_project->transferFunction(m_project->coloredVariable());
    change(tf);
    m_project->setTransferFunction(m_project->coloredVariable(), tf);
}

void TransferFunctionPanel::refresh()
{
    const int variable = m_project->coloredVariable();
    setEnabled(variable >= 0);
    m_refreshing = true;
    const TransferFunction tf = m_project->transferFunction(variable);
    m_variable->setText(variable >= 0 ? m_project->variableName(variable) : tr("No datafile"));
    m_preset->setCurrentText(tf.preset);
    m_auto->setChecked(tf.autoRange);
    m_log->setChecked(tf.log);
    if (!m_min->hasFocus())
        m_min->setText(QString::number(tf.min, 'g', 6));
    if (!m_max->hasFocus())
        m_max->setText(QString::number(tf.max, 'g', 6));
    m_scale->setValue(static_cast<int>(std::lround(std::log10(tf.opacityScale) * 100)));
    m_curve->setFunction(tf);

    // Histogram of the coloured variable over the current previews, across the range.
    std::vector<double> counts(kBins, 0.0);
    const bool log = tf.log && tf.min > 0.0;
    const double lo = log ? std::log(tf.min) : tf.min, hi = log ? std::log(tf.max) : tf.max;
    for (const BoxItem& b : m_project->boxes()) {
        const BoxPreview* p = m_project->preview(b.id);
        if (!p || p->variable != variable)
            continue;
        for (const float v : p->values) {
            if (std::isnan(v) || (log && v <= 0.0f))
                continue;
            const double x = ((log ? std::log(double(v)) : double(v)) - lo) / (hi - lo);
            if (x >= 0.0 && x <= 1.0)
                counts[std::min<size_t>(kBins - 1, static_cast<size_t>(x * kBins))] += 1.0;
        }
    }
    m_curve->setHistogram(counts);
    m_refreshing = false;
}
