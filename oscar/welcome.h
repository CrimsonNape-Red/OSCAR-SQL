/* Welcome page Header
 *
 * Copyright (c) 2019-2027 The OSCAR Team
 * Copyright (c) 2018 Mark Watkins
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of Source Code. */

#ifndef WELCOME_H
#define WELCOME_H

#include "welcomepagebase.h"

namespace Ui {
class Welcome;
}

class Welcome : public WelcomePageBase
{
    Q_OBJECT

public:
    explicit Welcome(QWidget *parent = 0);
    ~Welcome();

    void refreshPage() override;

private slots:
    void on_dailyButton_clicked();

    void on_overviewButton_clicked();

    void on_statisticsButton_clicked();

    void on_oximetryButton_clicked();

    void on_importButton_clicked();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    /*! \brief Shows the ResMed S9 card warning in colours that can be read on the current palette

        The warning's black and red are part of its translated text, so in dark mode they are
        replaced after translation; the text in welcome.ui must stay as the translations have it. */
    void applyWarningColors();
    void adjustInfoBrowserHeights();
    QString GenerateCPAPHTML();
    QString GenerateOxiHTML();
    QPixmap pixmap;
    QString m_warningHtml;      //!< The S9 card warning as translated, in its own colours
    Ui::Welcome *ui;
};

#endif // WELCOME_H
