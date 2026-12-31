package io.github.coozoo.qtmdview;

import android.content.Intent;

import org.qtproject.qt.android.bindings.QtActivity;

// Qt's activity, which keeps the intent it was opened with last: a file opened from a file
// manager while the program runs comes as a new intent (the activity is singleTop), and the
// program is told to read it (main.cpp). Coming back on screen is not enough: in split screen
// the program never leaves it.
public class MdViewActivity extends QtActivity
{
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

    private static native void intentChanged();
}
