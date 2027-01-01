// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.model

import android.os.Parcelable
import androidx.annotation.Keep
import kotlinx.parcelize.Parcelize

/**
 * An existing save that a game can start with. See Core::SaveSource, which has the same types.
 *
 * @param time When the save was last written, in seconds since 1970, or 0 if this is unknown.
 */
@Keep
@Parcelize
class SaveSource(val type: Int, val gameName: String, val time: Long, val location: String) :
    Parcelable {
    companion object {
        const val SHARED = 0
        const val OTHER_GAME = 1
        const val NEXT_TO_GAME = 2
    }
}
