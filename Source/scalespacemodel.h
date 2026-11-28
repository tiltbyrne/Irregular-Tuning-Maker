#ifndef SCALESPACEMODEL_H
#define SCALESPACEMODEL_H
#include <QAbstractTableModel>
#include <QObject>

#include "scaleSpace.h"
#include "settings.h"
#include "interval.h"

using WeightFunction = std::function<long double(long double)>;

class ScaleSpaceModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    explicit ScaleSpaceModel(QObject *parent = nullptr);

    explicit ScaleSpaceModel(ScaleSpace* initialScaleSpace,
                             QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    bool setData(const QModelIndex& index, const QVariant& value, int role) override;

    Qt::ItemFlags flags(const QModelIndex& index) const override;

    void setRange(int newRange);

    int getRange() const;

    void setScaleSpace(ScaleSpace* newScaleSpace);

    void setDisplayMode(DisplayMode newMode);

    void setIntervalMode(IntervalMode newMode);

    void setPrecision(const int& newPrecision);

    long double sizeValue(const int& noteFrom, const int& noteTo) const;
    //QString sizeText(const int& noteFrom, const int& noteTo) const;
    QString sizeText(long double intervalSize) const;

    long double weightValue(const int& noteFrom, const int& noteTo) const;

    //QString weightText(const int& noteFrom, const int& noteTo) const;
    QString weightText(long double intervalWeight) const;

    long double currentValue(const int& noteFrom, const int& noteTo) const;

    Interval interval(const int& noteFrom, const int& noteTo) const;

    void setAttenuation(double newAttenuation);

    int getPrecision() const;

    void setWeightMode(WeightMode newWeightMode);

    void setWeightFunction(const WeightFunction &newWeightFunction);

    IntervalMode getIntervalMode() const;

    DisplayMode getDisplayMode() const;

    void reset();

    WeightMode getWeightMode() const;

    QString defaultText() const;

    std::vector<int> getFixedNotes() const;

    void setFixedNotes(const std::vector<int> &newFixedNotes);

    void fixAllNotes();

    double getAttenuation() const;

    QString makeValue(int noteFrom, int noteTo) const;

signals:
    void weightModeArbitrary();

    void attenuationChanged();

private:
    int range{ 0 };

    int precision;

    double attenuation;

    double oldAttenuation;

    ScaleSpace* scaleSpace{ nullptr };

    DisplayMode displayMode{ DisplayMode::ratio };

    IntervalMode intervalMode{ IntervalMode::size };

    WeightMode weightMode{ WeightMode::Deterministic };

    WeightFunction weightFunction;

    struct CellCache
    {
        CellCache()
        {}
        CellCache(const Interval& i, const QString& s, const QString& w)
            : interval(i)
            , displaySize(s)
            , displayWeight(w)
        {}

        Interval interval;
        QString displaySize;
        QString displayWeight;
    };

    std::vector<int> fixedNotes;

    using TableCache = std::vector<CellCache>;
    mutable TableCache cache;

    long double calculateIntervalWeight(const long double& intervalSize) const;

    long double makeDataValue(const QModelIndex &index, const QVariant &value, const int& role, bool& isValid) const;

    long double forceEditValueRatio(const long double& size) const;

    void setSizeData(const QModelIndex &index, const long double& data);

    void setWeightData(const QModelIndex &index, const long double& data);

    void updateCache(const int& noteFrom, const int& noteTo) const;

    void updateCacheWeight(const int& noteFrom, const int& noteTo) const;

    void updateCacheWeight(long double newWeight, const int& noteFrom, const int& noteTo) const;

    void updateCache(const int& oldRange = 0) const;

    void refreshSizeDisplayCache() const;

    void refreshWeightCache() const;

    void updateDisplayCaches() const;

    CellCache& cellCache(const int& noteFrom, const int& noteTo) const;

    QString calculateValue(const int& noteFrom, const int& noteTo) const;

    void resizeCache(const int& oldRange) const;

    void resizeCacheColumns(const int& newRange) const;
};

#endif // SCALESPACEMODEL_H
