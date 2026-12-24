package com.khumam.gbaduo.player

import android.app.Dialog
import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.os.Bundle
import android.text.InputType
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.view.WindowManager
import android.widget.BaseAdapter
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.ScrollView
import android.widget.TextView
import androidx.appcompat.widget.AppCompatTextView
import androidx.core.widget.doAfterTextChanged
import com.khumam.gbaduo.library.ui.Fonts
import com.khumam.gbaduo.library.ui.Pixel
import com.khumam.gbaduo.library.ui.PixelBoxDrawable

/**
 * The in-game menu in the app's look: an ink panel with a purple outline, a Silkscreen title, and
 * rows that light up yellow with a pink outline under D-pad focus. Solid, and shown and hidden
 * without animation. A confirms, B and Back cancel.
 */
class PixelMenuDialog(
    context: Context,
    private val title: String,
    private val items: List<Pair<String, () -> Unit>>,
    /** The row that has the cursor when the menu opens. */
    private val focusIndex: Int = 0,
) : Dialog(context) {

    private var message: CharSequence? = null
    private var search: SearchOptions? = null
    private var searchList: ListView? = null
    private var keepsOpen = false

    /** For a list that is only read: pressing a row leaves it up. */
    internal fun keepOpen() = apply { keepsOpen = true }

    internal fun withMessage(text: CharSequence) = apply { message = text }

    internal fun withSearch(placeholder: CharSequence, emptyText: CharSequence) = apply {
        search = SearchOptions(placeholder, emptyText)
    }

    private fun dp(v: Float) = Pixel.dp(context, v).toInt()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        requestWindowFeature(Window.FEATURE_NO_TITLE)
        window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND)
            setDimAmount(0.3f)
            setGravity(Gravity.CENTER)
            setWindowAnimations(0) // no fade or zoom: it is there at once, and gone at once
        }

        val panel = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            background = PixelBoxDrawable(context, PANEL_FILL, shadowDp = 5f, borderDp = 3f, border = Pixel.PURPLE_LIGHT, shadowColor = SHADOW)
            val edge = dp(16f)
            setPadding(edge, edge - dp(2f), edge + Pixel.dp(context, 5f).toInt(), edge + Pixel.dp(context, 5f).toInt())
        }
        panel.addView(TextView(context).apply {
            text = title.uppercase()
            typeface = Fonts.display(context, bold = true)
            textSize = 15f
            letterSpacing = 0.08f
            setTextColor(Pixel.YELLOW)
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { bottomMargin = dp(10f) })

        message?.let { panel.addView(description(it), LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT).apply { bottomMargin = dp(8f) }) }

        val screen = context.resources.displayMetrics
        val width = minOf(dp(380f), (screen.widthPixels * 0.9f).toInt())
        search?.let { options ->
            addSearch(panel, options)
            setContentView(panel)
            window?.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE or WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN)
            window?.setLayout(width, (screen.heightPixels * 0.86f).toInt())
            searchList?.post { searchList?.requestFocusFromTouch() }
            return
        }

        val rows = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
        var first: View? = null
        items.forEachIndexed { index, (label, action) ->
            val row = row(label) { if (!keepsOpen) dismiss(); action() }
            if (keepsOpen) row.textSize = 13f   // text to read, not a choice: more of it on screen
            if (first == null || index == focusIndex) first = row
            rows.addView(row, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = dp(6f) })
        }
        val scroll = ScrollView(context).apply { isVerticalScrollBarEnabled = false; addView(rows) }
        panel.addView(scroll, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        setContentView(panel, ViewGroup.LayoutParams(width, ViewGroup.LayoutParams.WRAP_CONTENT))
        // Rows beyond ~80% of the screen's height scroll.
        window?.setLayout(width, WindowManager.LayoutParams.WRAP_CONTENT)
        scroll.post {
            val max = (screen.heightPixels * 0.8f).toInt() - panel.paddingTop - panel.paddingBottom - dp(40f)
            if (scroll.height > max) scroll.layoutParams = scroll.layoutParams.apply { height = max }
        }
        // From touch: the screen is usually in touch mode (the last input was a tap, or none yet), where a plain
        // requestFocus is ignored and the first D-pad press would light up the top row instead of this one.
        first?.post { first?.requestFocusFromTouch() }
    }

    private fun description(text: CharSequence) = TextView(context).apply {
        this.text = text
        typeface = Fonts.body(context)
        textSize = 13f
        setTextColor(Pixel.ON_INK_SOFT)
    }

    private fun addSearch(panel: LinearLayout, options: SearchOptions) {
        val input = EditText(context).apply {
            hint = options.placeholder
            inputType = InputType.TYPE_CLASS_TEXT
            setSingleLine(true)
            typeface = Fonts.body(context)
            textSize = 15f
            minHeight = dp(44f)
            setTextColor(Pixel.ON_INK)
            setHintTextColor(Pixel.ON_INK_SOFT)
            setPadding(dp(14f), dp(8f), dp(14f), dp(8f))
            background = PixelBoxDrawable(context, ROW_FILL, shadowDp = 0f, borderDp = 2f, border = ROW_BORDER,
                focusedBorder = Pixel.PINK)
        }
        val adapter = SearchAdapter(context, items)
        val list = ListView(context).apply {
            this.adapter = adapter
            selector = ColorDrawable(Color.TRANSPARENT)
            divider = ColorDrawable(Color.TRANSPARENT)
            dividerHeight = dp(6f)
            isVerticalScrollBarEnabled = false
            setOnItemClickListener { _, _, position, _ ->
                val (_, action) = adapter.getItem(position)
                dismiss()
                action()
            }
        }
        val results = FrameLayout(context).apply {
            val empty = description(options.emptyText).apply { gravity = Gravity.CENTER }
            addView(list, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            addView(empty, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            list.emptyView = empty
        }
        input.doAfterTextChanged { adapter.search(it.toString().trim()); list.setSelection(0) }
        panel.addView(input, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        panel.addView(results, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f).apply { topMargin = dp(8f) })
        searchList = list
    }

    private fun menuRow(view: TextView): TextView = view.apply {
        background = PixelBoxDrawable(
            context, ROW_FILL, shadowDp = 0f, borderDp = 2f, border = ROW_BORDER,
            focusedFill = Pixel.YELLOW, focusedBorder = Pixel.PINK,
        )
        typeface = Fonts.body(context, 600)
        textSize = 15f
        setTextColor(ColorStateList(arrayOf(intArrayOf(android.R.attr.state_focused), intArrayOf(android.R.attr.state_selected),
            intArrayOf()), intArrayOf(Pixel.INK, Pixel.INK, Pixel.ON_INK)))
        gravity = Gravity.CENTER_VERTICAL
        setPadding(dp(14f), dp(11f), dp(14f), dp(11f))
    }

    private fun row(label: String, onClick: () -> Unit): TextView = menuRow(TextView(context)).apply {
        text = label
        isClickable = true
        isFocusable = true
        setOnClickListener { onClick() }
    }

    private inner class SearchAdapter(private val rowContext: Context, private val all: List<Pair<String, () -> Unit>>) : BaseAdapter() {
        private var visible = all

        fun search(query: String) {
            visible = if (query.isEmpty()) all else all.filter { it.first.contains(query, ignoreCase = true) }
            notifyDataSetChanged()
        }

        override fun getCount() = visible.size
        override fun getItem(position: Int) = visible[position]
        override fun getItemId(position: Int) = position.toLong()

        override fun getView(position: Int, recycled: View?, parent: ViewGroup): View =
            (recycled as? TextView ?: menuRow(object : AppCompatTextView(rowContext) {
                // ListView owns focus. Draw its selected row just like a focused Quick Menu row.
                override fun onCreateDrawableState(extraSpace: Int): IntArray =
                    if (isSelected) mergeDrawableStates(super.onCreateDrawableState(extraSpace + 1), intArrayOf(android.R.attr.state_focused))
                    else super.onCreateDrawableState(extraSpace)
            })).apply { text = getItem(position).first }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            when (event.keyCode) {
                KeyEvent.KEYCODE_BUTTON_A -> {
                    val list = searchList
                    if (list?.hasFocus() == true && list.selectedItemPosition >= 0) {
                        val position = list.selectedItemPosition
                        list.performItemClick(list.selectedView, position, list.getItemIdAtPosition(position))
                    } else currentFocus?.performClick()
                    return true
                }
                KeyEvent.KEYCODE_BUTTON_B -> { cancel(); return true }
            }
        }
        return super.dispatchKeyEvent(event)
    }

    private data class SearchOptions(val placeholder: CharSequence, val emptyText: CharSequence)

    private companion object {
        // Solid: nothing behind shows through the panel or its rows.
        const val PANEL_FILL = Pixel.INK
        const val SHADOW = 0x99000000.toInt()
        const val ROW_FILL = Pixel.PURPLE_DARK
        const val ROW_BORDER = Pixel.PURPLE
    }
}
