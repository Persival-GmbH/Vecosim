// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_FRAME_METATYPE_H_
#define VECOSIM_GUI_FRAME_METATYPE_H_

#include <QMetaType>

#include "data/data_model.h"

// Frames are passed in queued signals from the loader and receiver threads to the GUI thread.
Q_DECLARE_METATYPE(vecosim::data::Frame)

#endif  // VECOSIM_GUI_FRAME_METATYPE_H_
