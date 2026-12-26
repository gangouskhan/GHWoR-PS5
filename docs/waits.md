# GHWoR thread waits on PS5

The build applies [game-waits.patch](../patches/game-waits.patch) to a copy
of the 2.2.0 source. It uses ReXGlue's POSIX synchronization backend.

- Workers hold a reference to the game's event throughout `WaitAny`. The
  original manual-reset event can wake them during shutdown. With
  `ghwor.job_wake_one` enabled, the job pulse hook sets a separate auto-reset
  event so one worker can take a new job. A 1 ms timeout keeps the queue
  moving if a pulse is missed. The existing sleep fallback handles errors.
- The two vertical blank callbacks have independent auto-reset events.
  Each counter uses prediction until its first signal, then waits for up to
  4 ms at a time. Each guest loop still checks its own counter on return.
- The spin, timer, GPU and job-group waits retain their original thresholds,
  settings and guest thread stop checks.

The patched translation unit compiled with the PS5 toolchain. All ten hook
symbols were present and the wait calls resolved to the same signatures as
the target ReXGlue threading object. A Linux smoke test with the POSIX
backend checked timeouts, one worker waking out of three, the other two
waking on shutdown, and the two independent callback signals. These checks
do not establish frame timing or thread behavior in a running title on PS5.
