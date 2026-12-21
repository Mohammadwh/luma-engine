#pragma once
#include <QObject>
#include <QUrl>
#include <QVariantList>

// A report is an allowlisted snapshot displayed on the System page.
// It never reads the journal, process command lines, profiles or core dumps.
class Diagnostics final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList checks READ checks NOTIFY changed)
    Q_PROPERTY(QVariantList incidents READ incidents NOTIFY changed)
    Q_PROPERTY(int issues READ issues NOTIFY changed)
    Q_PROPERTY(QString warning READ warning NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)

  public:
    explicit Diagnostics(QObject *parent = nullptr) : QObject(parent) {}
    QVariantList checks() const { return m_checks; }
    QVariantList incidents() const { return m_incidents; }
    int issues() const { return m_issues; }
    QString warning() const { return m_warning; }
    QString message() const { return m_message; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void exportReport(const QUrl &folder);

  signals:
    void changed();

  private:
    void readHistory();
    QVariantList m_checks, m_incidents;
    int m_issues = 0;
    QString m_warning, m_message;
};
