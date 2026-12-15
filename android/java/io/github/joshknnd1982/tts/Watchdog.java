package io.github.joshknnd1982.tts;

/**
 * Notices an engine that is stuck: one that has been working for a long time without
 * giving any sound. It then calls onStuck once (which stops the engine), so that the
 * screen reader gets an error and can go on, instead of waiting for ever while the
 * phone stays silent.
 *
 * Only the time inside the engine counts: while Android is taking a block of sound
 * (it may wait there until the sound before it has played), nothing is counted.
 * A thread of its own watches, and sleeps while nothing is being spoken.
 *
 * No Android classes are used here, so the desktop test runs it too. The same file is
 * in the Keynote Gold and SBTalker repositories; edit it in infovox-230-reborn.
 */
public final class Watchdog {
	private final long limit;
	private final Runnable onStuck;
	private final Object lock = new Object();
	/** nanoTime when the engine last got the work back; 0 while the sound is with Android */
	private volatile long since;
	private boolean active, closed, fired;

	public Watchdog(long limitMs, Runnable onStuck) {
		this.limit = limitMs * 1000000L;
		this.onStuck = onStuck;
		Thread t = new Thread("speech watchdog") {
			@Override
			public void run() {
				watch();
			}
		};
		t.setDaemon(true);
		t.start();
	}

	/** A request begins: the engine owes sound from now on. */
	public void begin() {
		synchronized (lock) {
			fired = false;
			since = System.nanoTime();
			active = true;
			lock.notifyAll();
		}
	}

	/** The engine has given a block of sound to Android. Cheap: called for every block. */
	public void out() {
		since = 0;
	}

	/** Android gave the work back to the engine. */
	public void in() {
		since = System.nanoTime();
	}

	/** The request is over. Returns true when the watchdog stopped it. */
	public boolean end() {
		synchronized (lock) {
			active = false;
			since = 0;
			return fired;
		}
	}

	public void close() {
		synchronized (lock) {
			closed = true;
			lock.notifyAll();
		}
	}

	private void watch() {
		while (true) {
			boolean stuck = false;
			synchronized (lock) {
				while (!closed && !active) {
					try {
						lock.wait();
					} catch (InterruptedException e) {
						return;
					}
				}
				if (closed)
					return;
				long s = since;
				long now = System.nanoTime();
				if (!fired && s != 0 && now - s > limit) {
					fired = true;
					stuck = true;
				} else {
					try {
						lock.wait(Math.max(50, Math.min(1000, limit / 4000000L)));
					} catch (InterruptedException e) {
						return;
					}
				}
			}
			if (stuck) {
				try {
					onStuck.run();
				} catch (Throwable t) {
					DebugLog.error("the watchdog could not stop the engine", t);
				}
			}
		}
	}
}
