/* BMC G3X Events-Only Session Unit Tests
 *
 * Tests how the BMC G3X parser turns the start and stop markers of a night without
 * waveform into sessions, including a start whose stop marker is missing (#459).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef BMCG3XEVTSESSIONTESTS_H
#define BMCG3XEVTSESSIONTESTS_H

#include "AutoTest.h"

class BmcG3xEvtSessionTests : public QObject
{
    Q_OBJECT

private slots:
    //! \brief Matched start and stop markers become sessions unchanged
    void testPairedMarkers();
    //! \brief A session without a stop ends at its last record
    void testMissingStopEndsAtLastRecord();
    //! \brief A stop missing mid-night does not shift the later pairs
    void testMissingStopMidNight();
    //! \brief A stop before the first start is ignored
    void testOrphanStopIgnored();
    //! \brief A stop closes one session only
    void testStopPairsOnce();
    //! \brief A session without a stop and with no later record is dropped
    void testMissingStopNoTimeDropped();
    //! \brief Every night of a real card (OSCAR_BMC_G3X_CARD) gives an importable session
    void testSampleCardNightsImportable();
};

DECLARE_TEST(BmcG3xEvtSessionTests)

#endif // BMCG3XEVTSESSIONTESTS_H
