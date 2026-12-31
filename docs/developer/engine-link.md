# The engine link

The Vecosim GUI (`vecosim`) runs a system (`.ssd`) in a separate engine process, `vecosim-cli serve`. All FMUs
run inside the engine and exchange OSI data by pointer (OSMP); the engine forwards the streams connected to the
visualizer node to the GUI, and both sides exchange control and status messages. This document describes
that link. It is internal to Vecosim: the GUI and its engine always come from the same build, and the Hello message
guards against a mismatching engine. The messages are defined in
[src/link/engine_link.proto](../../src/link/engine_link.proto) (protobuf 3, package `vecosim.link.proto`).

## Processes and channels

The GUI binds two ZeroMQ sockets on `tcp://127.0.0.1:*` (a free port chosen by the operating system), then starts one
engine process per run and passes both endpoints. The engine connects.

| Channel | GUI socket | Engine socket | Content |
|---|---|---|---|
| control | ROUTER, bound, `ZMQ_ROUTER_MANDATORY` | DEALER, connected | One `ControlMessage` per ZeroMQ message, both directions at any time |
| data | PULL, bound, high water mark 4, no conflation | PUSH, connected, high water mark 4 | Multi-part messages from the engine: a `DataHeader`, then the OSI bytes |

```
vecosim-cli serve <system.ssd> --control tcp://127.0.0.1:P1 --data tcp://127.0.0.1:P2 --parent-pid <pid>
            [--end-time T] [--pacing realtime|unlimited] [--output-dir D] [--log-file F] [--quiet|--verbose]
```

- Both endpoints must be `tcp://127.0.0.1:<port>`; anything else is a usage error (exit code 2).
- The session token is passed in the environment variable `VECOSIM_ENGINE_TOKEN` (32 hexadecimal digits), not on the
  command line, where other users could read it. Without a valid token the engine exits with code 2 before it connects.
- No end time is required (only headless runs need one). The run starts with `--pacing`, else the pacing stored
  in the system, else Real-time limited, and `Loaded.pacing` tells the GUI which; the GUI changes it at run
  time with `SetPacing`.
- The engine writes its own log (`--log-file`). The GUI names it after its session log with an `_engine<n>` suffix
  (`report::EngineLogPath()`), so both are rotated together and are easy to attach to a bug report.

## Security of the local link

Any local process can connect to a bound port. The link is protected against stray connections, not against processes
of the same user, which could read the engine's environment anyway:

- **Token.** The engine's `Hello` and every data header carry the session token. The GUI's control channel
  (`link::GuiControlChannel`) accepts nothing but a `Hello` with the right token from a peer it does not know yet; the
  sender of that `Hello` becomes the engine. From then on, messages of other peers are ignored and reported as a Warning,
  and commands are sent to the engine's ZeroMQ routing ID only, so a stray peer never receives a command (a DEALER pair
  would hand every second command to it). The GUI drops data messages without the right token.
- **Size limits.** The control channel refuses message parts larger than 1 MiB, the data channel larger than 1 GiB
  (`ZMQ_MAXMSGSIZE`). Every engine link socket drops messages with more parts than its protocol has (2 on the data
  channel, routing ID plus message on the GUI's control socket, 1 on the engine's), without keeping them.
- The GUI checks every data message before it decodes anything: a first part (the header) larger than 1 KiB, a header
  that cannot be read, a wrong token, or parts that do not match the header (a frame has two, a tick end one) drop the
  message with a Warning (`link::EngineStreamReceiver`).
- The control channel's routing IDs are the ones ZeroMQ's ROUTER generates. A stray peer cannot take over the engine's
  ID: generated IDs start with a zero byte, which an ID a peer sets itself must not, and a second peer with an ID that
  is already connected is refused (no `ZMQ_ROUTER_HANDOVER`). So the IDs need not be random.
- The engine connects only to loopback endpoints.

## Lifecycle

```
GUI                                              engine
 | bind control and data, start the engine         |
 |                                    <- Hello     |  token, protocol version, Vecosim version, PID, log file
 | (check token and version)                       |
 | Load ->                                         |  nothing is read or loaded before Load
 |                                    <- StateChanged(Loading)
 |                                    <- Loaded    |  name, start/stop time, end type, base period, streams, ground-truth input, pacing
 |                                    <- StateChanged(Ready)   all nodes initialized, paused before the first tick
 | Run / Pause / Step / SetPacing / Stop ->        |
 |                                    <- StateChanged, Progress (at most 10 per second), EngineReport
 |                                    <- Finished  |  the last control message; the process exits right after
```

- **Load** starts the engine thread, which reads the SSD, loads and checks the system, sends `Loaded`, and runs the
  system paused at the start time under a `cosim::RunControl`. The run first initializes every node, which can take
  long for FMUs (GPU sensor models), and sends `StateChanged(Ready)` only when it waits before the first tick. A system
  that cannot be loaded ends with `Finished(RUN_RESULT_UNSPECIFIED, exit_code 2)`; its problems arrive before as
  reports. A node that cannot be initialized ends the run with `Finished(RUN_RESULT_FAILED)` without a `Ready`; a Stop
  during the initialization ends it with `Finished(RUN_RESULT_INTERRUPTED)` without a `Ready` (and usually without a
  `StateChanged(Stopping)`). A run whose end time comes before every node's first step still waits once at the start
  time, so it sends `Ready` and ends after Run.
- **Run** resumes; **Pause** pauses between two ticks; **Stop** stops at the next node call, also while paused or
  while the engine waits for the GUI. Stop before Load ends the engine with exit code 130.
- **Step(input k)** runs until the visualizer received a message on input k, completes that tick and pauses;
  the GUI passes the ground-truth input. Step without an input runs one tick.
- **SetPacing** takes effect before the next tick; the pacer then starts a new reference.
- **StateChanged** reports Loading, Ready (paused before the first tick), Running (also while stepping), Paused and
  Stopping, each change once, with the simulation time of the last completed tick. Stopping comes only for a stop that
  takes effect between two ticks (e.g. while paused); a stop inside a tick ends the run with Finished directly. **Progress** carries that time,
  the number of completed ticks and the real-time factor; one is sent right before every state change and at
  the end, so the GUI's time is current when the run pauses or ends.
- **EngineReport** carries every report of the engine: its own, the FMUs' log messages and the
  totals of repeated reports (`occurrences`). The engine's log file has all of them; if the GUI does not read
  and more than 10000 reports wait, further ones are only logged, and a Warning tells how many were dropped.
- **Finished** is always the last control message of a clean end, with the run's result, the exit code that follows
  (0 completed, 1 failed, 2 not loaded, 130 stopped) and the trace files written. The engine tries to deliver
  it for 2 s, and its socket lingers 2 s more. The GUI reads every pending control message before it handles the end of
  the process; an end without `Finished` is a crash. `Finished` is last on the control channel only: the data
  channel is a separate socket, so data messages may still arrive after it; the GUI drains the data channel with a
  timeout of its own.

## Data channel

Each data message starts with a `DataHeader` that carries the token and either

- a `FrameHeader` (input, time, tick), followed by a second part with the serialized OSI message exactly as the
  producer wrote it (no re-serialization); or
- a `TickEnd` (tick, time) without a second part.

**Ticks.** A tick is one iteration of the master loop (`cosim::Simulation`). Ticks are counted from 1, as completed
ticks: the messages and the `TickEnd` of the k-th tick carry k, which is the value of `Progress.ticks` once that tick has
completed. So `Progress.ticks >= k` tells the GUI that tick k is complete in the engine, and frame sets can be keyed by
the tick number.

**Times.** `FrameHeader.time` is the simulation time the message belongs to, the end of its producer's step
(`cosim::OsiBuffer::Time()`), so streams of different rates can be compared exactly (ages). `TickEnd.time` is the
simulation time of the tick, the start of the steps in it.

**Order.** One PUSH socket carries everything in order. Within a tick the scheduler delivers messages in topological
order, so the ground-truth source's message comes before those of the sensors that read it, and every
message of tick k arrives before `TickEnd(k)`. A `TickEnd` follows every tick in which the visualizer received a
message; a tick that a stop or a failure interrupted has none, and its messages are incomplete.

**Backpressure.** Nothing is dropped. The visualizer node queues at most 8 messages or 256 MiB; when the queue
is full, the engine thread waits, so the simulation slows down to what the GUI receives. ZeroMQ's high water marks and
the TCP buffers add to the queue, so for small messages many more than 8 can be in flight. A stop request ends the wait.
At the end of the run the engine sends what is queued for at most 2 s and reports a Warning for what did not reach the
GUI.

**Streams.** Exactly the outputs connected to the visualizer's inputs `OSMPIn[n]` are forwarded; `Loaded.streams`
lists them (input `n - 1`, producer node and port, message type, OSI version). The visualizer shows GroundTruth,
SensorView and SensorData; any other type is a configuration error. `Loaded.ground_truth_input` is the
ground-truth source: the visualizer's `groundTruthInput` from the SSD annotation
(`<vc:Component groundTruthInput="OSMPIn[2]"/>`), else the first SensorView input, else the first input. A system without
a visualizer runs as well; nothing is forwarded then. Headless runs (`vecosim-cli run`) skip the visualizer.

## The end of the GUI

The engine stops the run when the GUI process (`--parent-pid`, required) has ended:

- On Linux, the engine asks the kernel for `SIGTERM` when its parent ends (`prctl(PR_SET_PDEATHSIG)`), which the
  interrupt handler turns into a clean stop (traces closed). The signal comes when the thread that started the
  engine ends, so the GUI starts the engine from its main thread. On Windows, the GUI's Job Object ends the engine.
- On all platforms, the engine checks once per second that the parent still runs and stops the run if not.
- If the run has not stopped 5 s after the GUI ended (an FMU hangs inside a call), the engine ends at once with exit
  code 130 and says so in its log.

## The GUI side

`gui::LiveSession` runs one engine process per run (`gui::EngineProcess`, started from the GUI's main thread). The
control channel (`link::EngineLinkClient`) and the data channel (`link::EngineStreamReceiver`) are read on threads of
their own. The data channel collects the messages of a tick until its `TickEnd` and merges complete ticks into
one waiting update, so the GUI draws the newest complete frame set and never builds a backlog, while nothing is dropped
on the link. When the engine process ends, the GUI first reads the control channel: after an exit it waits for
`Finished` (at most 2 s), so a `Finished` sent right before the exit is never taken for a crash; after a crash, nothing
more can come, and two quiet polls of the channel suffice. After `Finished`, it keeps reading the data channel for 2 s.
A new run starts only when the last engine has ended. Before its `Hello`, an engine cannot receive `Stop`, so stopping
or closing then ends it at once.

- **Readiness.** After `Ready`, the GUI steps to the ground-truth source's first message and offers the run only once
  the view has drawn that frame set completely, or at the latest 60 s after it arrived (with a Warning). Play pressed
  meanwhile is remembered and sent as `Run` then.
- **Stop.** `Stop` is followed by `Finished` and the end of the process. If the engine has not ended 5 s after
  `Stop`, e.g. because an FMU hangs inside a call, the GUI kills it and reports an Error; the run counts as crashed,
  and the frames received so far stay.
- **Closing.** Closing the window, quitting or opening something else sends `Stop` and returns at once; the engine keeps
  its channels until it has ended and is killed if it has not ended within 5 s. A new run of the same window waits
  until such an engine has ended, so two engines never write the same traces. When the GUI process itself ends, it
  waits for such engines at most until their 5 s have passed, then kills them.
- **Arguments.** The GUI passes `--pacing` only for a system without a stored pacing and only when the user has chosen a pacing in the
  playback bar (remembered across systems and restarts in the GUI's settings). The pacing stored in the system wins,
  and the engine resolves it; the user's choice applies to systems without one. The traces listed in
  `Finished` are offered in the GUI (File > Traces of the Last Run).
- **GPU.** The engine inherits the GUI's environment. `vecosim-cli` exports the symbols that make NVIDIA and AMD
  drivers prefer the dedicated GPU, and `platform::EngineGpuEnvironment()` can set the NVIDIA PRIME render offload
  variables for the engine on Linux (`LiveSession::SetGpuPreference()`); the GUI offers no GPU choice yet, so nothing is
  set.

## Versioning

`Hello.protocol_version` is `link::kProtocolVersion` (1). New fields and messages get new numbers and are ignored by
old readers; a change that old readers would misread raises the version. `Loaded.pacing` (8) was added that way: a
reader without it sees Real-time limited, the value it assumed before. The GUI refuses an engine of another version
with an Error that names the engine's path and Vecosim version.
