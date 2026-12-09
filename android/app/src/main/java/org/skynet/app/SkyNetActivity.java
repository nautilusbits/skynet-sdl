package org.skynet.app;

import android.os.Bundle;
import android.view.ViewGroup;
import org.libsdl.app.SDLActivity;

/**
 * The game's activity. SDLActivity loads libmain.so and calls SDL_main on a
 * thread of its own, which runs the game's main().
 *
 * At a start without game data main() runs the setup (SetupUi's dialogs over
 * the surface): the player's SkyNET folder played in place with All files
 * access, or copied into this app's external files folder
 * (Android/data/net.skynetport.skynet/files) with its mods synced.
 */
public class SkyNetActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        SetupUi.addShortcut(this);
    }

    /** SDL3 is static inside libmain.so (source and SDK builds): no libSDL3.so. */
    @Override
    protected String[] getLibraries() {
        return new String[] {"main"};
    }

    /** Back from the All files access screen (SetupUi.requestAccess). */
    @Override
    protected void onResume() {
        super.onResume();
        SetupUi.resumed();
    }

    /** The storage permission was answered (Android 10 and older). */
    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        SetupUi.answered(requestCode);
    }

    /** The setup's waits end with the activity. */
    @Override
    protected void onDestroy() {
        SetupUi.release();
        super.onDestroy();
    }

    /** The views over SDL's surface (SetupUi's backdrop). */
    static ViewGroup layout() {
        return mLayout;
    }
}
