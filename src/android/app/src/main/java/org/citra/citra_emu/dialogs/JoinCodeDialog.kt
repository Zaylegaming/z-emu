// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.dialogs

import android.content.Context
import android.content.res.Configuration
import android.os.Bundle
import android.view.View
import android.view.inputmethod.EditorInfo
import androidx.core.widget.doOnTextChanged
import com.google.android.material.bottomsheet.BottomSheetBehavior
import com.google.android.material.bottomsheet.BottomSheetDialog
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.DialogJoinCodeBinding
import org.citra.citra_emu.utils.NetPlayManager

/** Asks for the code of an invitation, and joins the room. */
class JoinCodeDialog(context: Context, private val invitation: String = "") :
    BottomSheetDialog(context) {
    private lateinit var binding: DialogJoinCodeBinding
    private var isJoining = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        behavior.state = BottomSheetBehavior.STATE_EXPANDED
        behavior.skipCollapsed =
            context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE

        binding = DialogJoinCodeBinding.inflate(layoutInflater)
        setContentView(binding.root)

        binding.code.doOnTextChanged { _, _, _, _ ->
            binding.codeLayout.error = null
            updateButton()
        }
        binding.code.setOnEditorActionListener { _, action, _ ->
            if (action == EditorInfo.IME_ACTION_GO) join()
            action == EditorInfo.IME_ACTION_GO
        }
        binding.btnConfirm.setOnClickListener { join() }
        binding.code.setText(NetPlayManager.netPlayParseCode(invitation))
        updateButton()

        setOnDismissListener {
            NetPlayManager.isShowingErrors = false
            if (isJoining) {
                // Stops looking for the host.
                Thread { NetPlayManager.netPlayLeaveRoom() }.start()
            }
        }
    }

    private fun getCode() = NetPlayManager.netPlayParseCode(binding.code.text.toString())

    private fun updateButton() {
        binding.btnConfirm.isEnabled = !isJoining && getCode().isNotEmpty()
        binding.btnConfirm.setText(
            if (isJoining) R.string.disabled_button_text else R.string.multiplayer_join_room
        )
        binding.code.isEnabled = !isJoining
        binding.password.isEnabled = !isJoining
    }

    private fun join() {
        val code = getCode()
        if (isJoining || code.isEmpty()) {
            return
        }
        isJoining = true
        NetPlayManager.isShowingErrors = true
        binding.codeLayout.error = null
        binding.passwordLayout.error = null
        updateButton()
        NetPlayManager.joinWithCodeAsync(code, binding.password.text.toString()) { status ->
            isJoining = false
            NetPlayManager.isShowingErrors = false
            if (!isShowing) {
                return@joinWithCodeAsync
            }
            updateButton()
            when (status) {
                NetPlayManager.NetPlayStatus.NO_ERROR -> {
                    dismiss()
                    NetPlayDialog(context).show()
                }

                NetPlayManager.NetPlayStatus.WRONG_PASSWORD -> {
                    // The first time, the player could not know.
                    if (binding.passwordLayout.visibility == View.VISIBLE) {
                        binding.passwordLayout.error =
                            NetPlayManager.getStatusText(context, status)
                    }
                    binding.passwordLayout.visibility = View.VISIBLE
                    binding.password.requestFocus()
                }

                else -> binding.codeLayout.error = NetPlayManager.getStatusText(context, status)
            }
        }
    }
}
