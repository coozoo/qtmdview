package io.github.coozoo.qtmdview;

import android.content.Intent;

import org.qtproject.qt.android.bindings.QtActivity;

// Qt's activity, which keeps the intent it was opened with last: a file opened from a file
// manager while the program runs comes as a new intent (the activity is singleTop), and the
// program reads it when it comes back on screen (main.cpp)
public class MdViewActivity extends QtActivity
{
    @Override
    public void onNewIntent(Intent intent)
    {
        super.onNewIntent(intent);
        setIntent(intent);
    }
}
