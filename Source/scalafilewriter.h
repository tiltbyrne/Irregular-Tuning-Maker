#ifndef SCALAFILEWRITER_H
#define SCALAFILEWRITER_H

#include <QVector>
#include <QString>
#include "globals.h"

class ScalaFileWriter
{
public:
    static bool writeSCL(const QString& fileName,
                         const std::vector<long double>& ratios,
                         const QString& description = "Tuning made in" + globals::appName,
                         QString* errorMessage = nullptr
        );
};

#endif // SCALAFILEWRITER_H
