#pragma once

#include <QDoubleSpinBox>

namespace cueba::ui {

// Case numérique décimale qui accepte la virgule ET le point, quelle que soit la langue du système
// (clavier AZERTY : « -6,5 » ; pavé numérique : « -6.5 »). La case de Qt seule, en français,
// ignorait le point : « -6.5 » devenait -65 dB (trouvé à l'étape 8, après P3-9).
class DecimalSpinBox : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;

    QValidator::State validate(QString& input, int& pos) const override
    {
        QString text = normalized(input);
        const QValidator::State state = QDoubleSpinBox::validate(text, pos);
        if (state != QValidator::Invalid)
            input = text;
        return state;
    }
    double valueFromText(const QString& text) const override { return QDoubleSpinBox::valueFromText(normalized(text)); }

private:
    QString normalized(QString text) const
    {
        const QString point = locale().decimalPoint();
        text.replace(QLatin1Char('.'), point).replace(QLatin1Char(','), point);
        return text;
    }
};

} // namespace cueba::ui
