package io.github.coozoo.qtmdview;

import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

import org.qtproject.qt.android.bindings.QtActivity;

// Qt's activity, which keeps the intent it was opened with last: a file opened from a file
// manager while the program runs comes as a new intent (the activity is singleTop), and the
// program is told to read it (main.cpp). Coming back on screen is not enough: in split screen
// the program never leaves it.
//
// The status bar is hidden, for the text (a swipe from the top shows it a while). Not by a
// full-screen theme: a full-screen window is not made smaller for the keyboard, which then
// covered the source being typed in.
public class MdViewActivity extends QtActivity
{
    @Override
    public void onCreate(Bundle savedInstanceState)
    {
        super.onCreate(savedInstanceState);
        hideStatusBar();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus)
    {
        super.onWindowFocusChanged(hasFocus);
        // shown again by the system after a dialog, another app over it, or a swipe
        if (hasFocus)
            hideStatusBar();
    }

    @Override
    public void onNewIntent(Intent intent)
    {
        super.onNewIntent(intent);
        setIntent(intent);
        try {
            intentChanged();
        } catch (UnsatisfiedLinkError e) {
            // not registered yet (the program is starting): it reads the intent once it runs
        }
    }

    private void hideStatusBar()
    {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars());
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN);
        }
    }

    private static native void intentChanged();
}
