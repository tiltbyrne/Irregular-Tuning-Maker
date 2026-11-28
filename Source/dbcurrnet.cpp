#include "dbcurrnet.h"
#include "utilities.h"

dbCurrnet::dbCurrnet(
    const QString& path)
    : path(path)
    , connectionName(QUuid::createUuid().toString())
{
}

dbCurrnet::~dbCurrnet()
{
    database.close();
    database = QSqlDatabase();

    QSqlDatabase::removeDatabase(connectionName);
}

bool dbCurrnet::open()
{
    database = QSqlDatabase::addDatabase("QSQLITE", connectionName);

    database.setDatabaseName(path);

    if (!database.open())
        return false;

    return createTables();
}

bool dbCurrnet::createTables()
{
    QSqlQuery query(database);

    return query.exec(R"(
        CREATE TABLE IF NOT EXISTS matrix (
            row_id INTEGER,
            col_id INTEGER,
            value TEXT,
            PRIMARY KEY(row_id, col_id)
        )
    )");
}

bool dbCurrnet::savePattern(const IntervalSizePattern& pattern)
{
    if (!database.transaction())
        return false;

    QSqlQuery query(database);

    if (!query.exec("DELETE FROM matrix"))
    {
        qWarning() << query.lastError();
        database.rollback();
        return false;
    }

    if (!query.prepare(R"(
        INSERT INTO matrix
        (row_id, col_id, value)
        VALUES (?, ?, ?)
    )"))
    {
        qWarning() << query.lastError();
        database.rollback();
        return false;
    }

    for (qsizetype row = 0; row < pattern.size(); ++row)
    {
        for (qsizetype column = 0;
             column < pattern[row].size(); ++column)
        {
            query.bindValue(0, row);
            query.bindValue(1, column);
            query.bindValue(2, ldtqs(pattern[row][column]));

            if (!query.exec())
            {
                qWarning() << query.lastError();
                database.rollback();
                return false;
            }
        }
    }

    if (!database.commit())
    {
        qWarning() << database.lastError();
        database.rollback();
        return false;
    }

    return true;
}

IntervalSizePattern dbCurrnet::loadPattern()
{
    IntervalSizePattern pattern;

    QSqlQuery query(R"(
        SELECT row_id, col_id, value
        FROM matrix
        ORDER BY row_id, col_id
    )", database);

    while (query.next())
    {
        const auto row{ query.value(0).toInt() };

        const auto col{ query.value(1).toInt() };

        const auto value{ std::stold(query.value(2).toString().toStdString())};

        if (pattern.size() <= row)
            pattern.resize(row + 1);

        if (pattern[row].size() <= col)
            pattern[row].resize(col + 1);

        pattern[row][col] = value;
    }

    return pattern;
}
