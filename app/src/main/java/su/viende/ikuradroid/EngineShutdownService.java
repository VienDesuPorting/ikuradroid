package su.viende.ikuradroid;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

/**
 * Relays the app task's removal ("closed from the recents list") to the
 * engine process. The game runs in the ":game" process: on a stock build
 * the swipe destroys the activity and onDestroy's nativeSendQuit ends the
 * run cleanly (the host's QUIT path is a frame-edge stop), but some OEM
 * builds keep the cached process alive with no lifecycle call at all - the
 * engine thread keeps spinning and its music keeps playing. The service
 * lives in the default process (the task's own process, so onTaskRemoved
 * arrives); it sends an in-app broadcast the game's activity answers by
 * quitting, and then goes away. No receiver on the other end means no
 * game is running - nothing to quit.
 */
public class EngineShutdownService extends Service {

    /** In-app action: the game process quits the running title. */
    public static final String ACTION_QUIT_ENGINE = "su.viende.ikuradroid.QUIT_ENGINE";

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onCreate() {
        super.onCreate();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        // A plain started service: staying alive is the whole point (a
        // stopped service gets no onTaskRemoved), and it does nothing else.
        return START_STICKY;
    }

    @Override
    public void onTaskRemoved(Intent rootIntent) {
        // setPackage keeps the implicit broadcast inside the app, so it
        // never leaves and nobody else can subscribe to it.
        Intent quit = new Intent(ACTION_QUIT_ENGINE);
        quit.setPackage(getPackageName());
        sendBroadcast(quit);
        stopSelf();
    }
}
