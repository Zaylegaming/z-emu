// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fragments

import android.app.Dialog
import android.content.DialogInterface
import android.os.Bundle
import android.text.format.DateUtils
import android.widget.RadioGroup
import android.widget.Toast
import androidx.core.os.BundleCompat
import androidx.core.os.bundleOf
import androidx.fragment.app.DialogFragment
import androidx.fragment.app.Fragment
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.withStarted
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.radiobutton.MaterialRadioButton
import java.util.concurrent.CompletableFuture
import kotlinx.coroutines.launch
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.DialogSaveBinding
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.model.SaveSource
import org.citra.citra_emu.utils.GameHelper

/** Asks which save a game should start with. */
class SaveDialogFragment : DialogFragment() {
    private var _binding: DialogSaveBinding? = null
    private val binding get() = _binding!!

    override fun onCreateDialog(savedInstanceState: Bundle?): Dialog {
        _binding = DialogSaveBinding.inflate(layoutInflater)
        val sources = BundleCompat.getParcelableArrayList(
            requireArguments(),
            SOURCES,
            SaveSource::class.java
        )!!

        binding.textMessage.text =
            getString(R.string.choose_save_message, requireArguments().getString(GAME_NAME))
        sources.forEachIndexed { index, source -> addChoice(index, getDescription(source)) }
        addChoice(sources.size, getString(R.string.choose_save_empty))

        return MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.choose_save)
            .setView(binding.root)
            .setPositiveButton(android.R.string.ok) { _: DialogInterface, _: Int ->
                answer.complete(binding.choices.checkedRadioButtonId - getViewId(0))
            }
            .setNegativeButton(android.R.string.cancel, null)
            .create()
            .apply {
                setCanceledOnTouchOutside(false)
                // No choice is more likely than the others, and the question does not come back.
                setOnShowListener {
                    val okButton = getButton(DialogInterface.BUTTON_POSITIVE)
                    okButton.isEnabled = binding.choices.checkedRadioButtonId > 0
                    binding.choices.setOnCheckedChangeListener { _, _ -> okButton.isEnabled = true }
                }
            }
    }

    override fun onDismiss(dialog: DialogInterface) {
        super.onDismiss(dialog)
        // Android shows the dialog again after a change such as a rotation of the screen.
        if (activity?.isChangingConfigurations != true) {
            answer.complete(CANCEL)
        }
    }

    override fun onDestroyView() {
        super.onDestroyView()
        _binding = null
    }

    private fun addChoice(index: Int, description: String) {
        val button = MaterialRadioButton(requireContext()).apply {
            // Android only restores the choice if the views have the same IDs.
            id = getViewId(index)
            text = description
        }
        binding.choices.addView(
            button,
            RadioGroup.LayoutParams(
                RadioGroup.LayoutParams.MATCH_PARENT,
                RadioGroup.LayoutParams.WRAP_CONTENT
            )
        )
    }

    private fun getDescription(source: SaveSource): String {
        val description = when (source.type) {
            SaveSource.SHARED -> getString(R.string.choose_save_shared)
            SaveSource.OTHER_GAME -> getString(R.string.choose_save_other_game, source.gameName)
            else -> getString(R.string.choose_save_next_to_game)
        }
        if (source.time == 0L) {
            return description
        }
        val time = DateUtils.formatDateTime(
            requireContext(),
            source.time * 1000,
            DateUtils.FORMAT_SHOW_DATE or DateUtils.FORMAT_SHOW_YEAR or
                DateUtils.FORMAT_NUMERIC_DATE or DateUtils.FORMAT_SHOW_TIME
        )
        return "$description ($time)"
    }

    companion object {
        private const val TAG = "SaveDialogFragment"

        private const val GAME_NAME = "gameName"
        private const val SOURCES = "sources"

        private const val CANCEL = -1

        /** The position of the choice of the user, or CANCEL. */
        @Volatile
        private var answer = CompletableFuture<Int>()

        private fun getViewId(index: Int) = index + 1

        /**
         * Asks which save the game should start with if this is not clear, and waits for the
         * answer. Never call this on the main thread.
         *
         * @param path The path that the emulator opens.
         * @return Whether the game should start.
         */
        fun chooseSave(parent: Fragment, game: Game, path: String): Boolean {
            val sources = NativeLibrary.getSaveSources(path)
            if (sources.isEmpty()) {
                return true
            }
            if (sources.size == 1 && sources[0].type == SaveSource.SHARED &&
                !GameHelper.hasSimilarGame(game)
            ) {
                // The save is from before games were told apart, and can only be the one of this
                // game.
                return true
            }

            val newAnswer = CompletableFuture<Int>()
            answer = newAnswer
            parent.lifecycleScope.launch {
                parent.withStarted {
                    SaveDialogFragment().apply {
                        arguments = bundleOf(
                            GAME_NAME to game.filename,
                            SOURCES to arrayListOf(*sources)
                        )
                    }.show(parent.childFragmentManager, TAG)
                }
            }.invokeOnCompletion { error ->
                if (error != null) {
                    newAnswer.complete(CANCEL)
                }
            }

            val choice = newAnswer.get()
            if (choice == CANCEL) {
                return false
            }
            if (NativeLibrary.startWithSave(path, sources.getOrNull(choice))) {
                return true
            }
            parent.activity?.let {
                it.runOnUiThread {
                    Toast.makeText(it, R.string.choose_save_error, Toast.LENGTH_LONG).show()
                }
            }
            return false
        }
    }
}
