# A server and Matter in one image

What it takes to run Matter beside a server on the original bridge. Findings of 26 and 27 December 2026, on the smaller device tables of [`memory-savings.md`](memory-savings.md).

**A plan, not built, and as it was on 27 December 2026.** Wanted, at low priority ([`decisions.md`](../../decisions.md), "A server and Matter in one image"). It came from a trial whose image linked and did nothing more. That code was not kept, and nothing here has run on hardware.

**Read it with this in mind:**

- **Measure again before building.** The figures are of the code of that day, which has grown since. File and function names may have changed too. "Room" is what the notes now call a zone.
- **Decided since** (jeverley, 2026-12-30), for an image with a server and Matter alone: Matter writes no schedules there and makes no changes with a duration, so the hot water has no boost there. **With no server Matter has the boost,** and that is built ([`matter.md`](../../matter.md), "Boost and modes of the hot water"). Where "Hot water", "What an app can do" and "Steps" leave the boost open, that counts.
- **In `main` already:** a frame waits in the Ethernet chip when no receive buffer is free (`boards/ib01/net_rx.c`). The other savings below are not taken from the trial.

**[V]** measured on a bridge, by the original project before Matter. **[V build]** read from an image. **[D]** documented. **[I]** inferred.

## Answer

- **It fits, on paper,** with five apps, groups and the code for schedules. 4,752 bytes of fixed memory stay free, and 4,096 are wanted.
- **What pays for it:** 4 receive buffers in place of 6, and three small savings inside Matter.
- **The heap stays at 32 KB,** the size of every image with a server. Without a server Matter keeps its 24 KB.
- **What could still stop it** shows only on a real bridge: the lowest free heap, the network with 4 buffers, and whether a room's device accepts the message that ends a manual change.

## What the trial changed

The build refuses a server with Matter. The trial had an option of its own to allow it.

| Change | In which images | Saved |
| :--- | :--- | ---: |
| A subscription keeps its paths in 16 bits (`protocols/matter/mt_im.c`) | Both with Matter | 296 |
| Matter's messages are sent from where they are, not copied into lwIP's heap first (`boards/ib01/matter/matter_lwip.c`) | Both with Matter | No fixed memory, about 1.3 KB of lwIP's heap at its fullest **[I]** |
| lwIP remembers 4 destinations, not 12 (`boards/ib01/lwipopts.h`) | Server and Matter | 320 |
| 4 receive buffers, not 6 (`boards/ib01/lwipopts.h`) | Server and Matter | 3,104 |
| A frame waits in the Ethernet chip when no buffer is free (`boards/ib01/net_rx.c`) | All | None, it costs up to 16 |

**Checked** on a computer, 27 December 2026: all host tests, the seven images and the code that answers a device in time (the same as without the trial), the eight runs with real apps, and 15 minutes of the fuzzer. All of that is with no server. The image with both was only linked. The eight runs and the fuzzer came before frames waited in the chip, whose code they do not have.

## Fixed memory

Of 126,976 bytes, with tanoclo and a 32 KB heap **[V build]**. All rows but the first have the savings inside Matter.

| Image | Left |
| :--- | ---: |
| Server, `BRIDGE_MODEL=1`, no Matter | 19,224 |
| Server and Matter, 6 receive buffers | 1,344 |
| **The plan: 4 receive buffers** | **4,768**, and 4,752 now that frames wait |
| Also without the code for schedules | 5,352 |
| Also with 4 KB of lwIP's own heap, not 6 | 7,400 |

The parts that are missing need perhaps 100 bytes more **[I]**. The plan's image has 336,940 bytes of 458,752 in flash. The `tado` image was not built, as it needs the owner's certificate.

Leaving out groups would save 676 and each app 1,128, measured on an older image. The standard requires groups of a thermostat, and five apps **[D]**, so neither is in the plan.

### Are four receive buffers enough?

Yes, now that a frame waits in the Ethernet chip when none is free (`boards/ib01/net_rx.c`). As it was, not even six were.

- **Only the server's data holds buffers,** until the session reads it. Matter copies a message and gives its buffer back at once **[D]**.
- **Each frame takes a whole buffer,** so a few short messages from the server can hold them all while the task is in a long step **[D]**. At most 2 of 6 were in use on a bridge, with a server alone **[V]**.
- **A frame with no buffer was dropped.** TCP sends it again. Nobody does so for a message to a group.
- **Now it stays in the chip,** which has 6.5 KB for them, until the session has read. After 10 passes with none free it is dropped as before, as the frame that the session waits for may be behind it.

Messages to groups that were lost, of 2,000, two in each burst **[V host]**:

| Short messages from the server in the burst | 6 buffers, as it was | 4 buffers, as it was | 4 buffers, frames wait |
| ---: | ---: | ---: | ---: |
| 2 | 0 | 0 | 0 |
| 4 | 0 | 407 | 0 |
| 6 | 294 | 837 | 0 |
| 8 | 667 | 1,107 | 0 |
| 10 | 948 | 1,308 | 0 |
| 14 | 1,181 | 1,449 | 0 |

The server's own messages were read within 4 ms, and none had to be sent again. As it was, that took up to 601 ms.

This is `tests/host/test_net_rx.c`: the real receive code and the real lwIP, with a model of the chip and of the server, and no encryption. How often a server sends such bursts is not known. A burst that fills the chip still loses frames, as before.

## Heap

The connection and Matter share one task, which does one step at a time. What counts is what a handshake holds between two steps, plus 3,456 for one step of Matter's cryptography.

| Lowest free heap of 32 KB | tanoclo | tado |
| :--- | ---: | ---: |
| Server alone **[V]** | 8,568 | 6,328 |
| Matter's step inside a handshake, worst case **[I]** | 5,112 | 2,872 |

2,048 are to stay free, so 32 KB holds the worst case. To be safe, Matter should start such a step only when enough heap is free for it. That is a test of the heap and not of time, so a server that stalls cannot make it run out.

Buffers that are lent (1,024 for an update, 1,536 for a new device) need a limit of their own in this image, `HEAP_BORROW_KEEP` of about 7,000 **[I]**. Matter's present 4,480 is too low here.

## Stack

It fits the network task's 6 KB with no change. The server's session used 2,712 bytes against tado's cloud **[V]**, and pairing with Matter 2,950 in an emulator **[D]**. They run one after another, so about 3.1 KB stay free **[I]**.

One pass can hold a handshake step (731 ms at most **[V]**) and a step of Matter (366 ms **[V]**). `watchdog_make_room()` between them already leaves time for the watchdog **[D]**.

## More savings inside Matter

Not built, and not needed for the plan.

| Change | Saved |
| :--- | ---: |
| Pairing's working data, a list of rules being written, and the copy of a record are lent from the heap | about 1,360 |
| Names of removed apps, if the status page removes none | 170 |
| A change bit for names in the framework, in place of Matter's own sums | 162 |
| Two keys of each app are worked out when needed | about 120 **[I]** |

## Schedules

- **Beside a server an app cannot change the week,** as the bridge does not know the server's schedule. So the feature (`MSCH`) must not be shown there, though its code may stay in the image.
- **The standard allows it.** `MSCH` and presets (`PRES`) are both optional **[D]**.
- **The preset "Schedule" can stay** if a manual change can be ended (next section). It needs no week, only the present target and whether a manual change is on, which `bridge_schedule_now_get()` gives beside a server too **[D]**.
- **One trap:** `mt_week_is_there()` counts every answer but "no schedule" as a week. Beside a server the answer is "not known", so each room would claim to have one **[D]**.

## Back to the schedule

**It looks possible, but nobody has tried it.** A room's device reports a change to the server as its own when it gets `PUT z/s?lid=N`. If that message sets `6240` back to 0, the device sends `DELETE .../overlay`, which is how the server learns that a manual change has ended **[D]**. The bridge has the rest of the message, as it keeps each zone's last state **[D]**.

- With no server, the bridge ends a change with the cloud's own form, `id=`. **That one must not be used here:** the device reports nothing for it, so the server would not know.
- `lid=` has never been sent by this bridge on the air. For a room that a wireless receiver runs, the server may never hear of the change **[D]**.
- **If it fails,** an app shows a target, heat and off, and no preset. A change made in Matter then ends as a turn of the valve's wheel does: by the owner's setting at tado, in the tado app, or at the device **[I]**.

## Hot water

A boost is mandatory for a water heater **[D]**, and it has to end.

- **If the change can be ended,** a boost goes back to the server's schedule, and little changes.
- **If not,** the bridge can only turn the water off, and the schedule would stay suspended until someone resumes it at tado. Then hot water should be a plain on and off, with no boost.

## Pairing

There is no config page beside a server. Recommended:

- **A short press of the pair button** opens Matter's window. Beside a server that press does nothing today **[D]**. Holding it still pairs a tado device.
- **The status page shows the code** while the window is open, and the list of apps. It changes nothing itself. Anyone on the home network can read the code in that time.
- **Further apps** can be let in by one that is paired already.
- **Removing one app** is done in that app. Releasing the reset button after 10 to 20 seconds removes all of them, which works in this image as it is **[D]**. Removing a single lost app needs a button on the page and a lock for it, so I would leave that out at first.

## Records

They work beside a server, by the code **[I]**, and the image links with them **[V build]**.

- The flash area is writable in every image, and every factory reset clears it **[D]**.
- One task does all flash work, and only at a quiet moment of the radio **[D]**. The server's own records use the same task, so they take turns.
- Records open only once an update is confirmed **[D]**. Beside a server that takes a session, so after an update with the server out of reach, apps would wait **[I]**.

## Names, rooms and devices

- **Rooms are called "Room 1", "Room 2".** Nothing that the bridge passes on is known to carry tado's names **[D]**. The owner names them in the app. The bridge cannot keep a name from an app beside a server, so the name should be read only at first.
- **After a restart** the rooms are there, but a change is refused until the room's device is heard: up to 20 minutes, as devices read their state every 1,200 seconds **[D]**. An app gets an error and keeps the old value.
- **On the first start** rooms appear one by one as they are heard **[I]**.

## Who wins

- **Both change a room at once:** the last change to reach the device counts, and the app and the server both hear of it afterwards **[I]**.
- **The server is out of reach:** Matter still changes the room. The device's report to the server can be lost, as the bridge dropped such messages in an outage **[V]**. Once the server is back, its older state may replace the change at the device's next read **[I]**. To be tried on a bridge.

## What an app can do

| | Matter, no server | HomeKit beside a server | Matter beside a server |
| :--- | :--- | :--- | :--- |
| Temperature, humidity, batteries | Yes | Yes | Yes |
| Target, off and heat | Yes | Yes | Yes |
| Back to the schedule | Yes | No | If it can be tried and works |
| Read and edit the week | Yes | No | No, in the tado app |
| Hot water boost | Yes | No | If it can be tried and works |
| Groups of rooms | Yes | No | Yes |
| Names | From the config page | "Room N" | "Room N" |
| Apps | Five | One connection at a time | Five |

## What is missing

In the framework (`bridge/`, not changed here):

| Call | What it should do | Step |
| :--- | :--- | ---: |
| `BRIDGE_COMMAND_RESUME` beside a server | Send `PUT z/s?lid=N` with `6240`=0 and the zone's own `61e0` and `6200`. Refuse while the zone's state or device is not known | 2 |
| A sign that a manual change began or ended | A change bit, as there is none today | 4 |
| `bridge_apps.h` on the status page | Show the window, code and list. A short press opens the window | 5 |

Elsewhere: the test of the free heap before a step of cryptography, the new `HEAP_BORROW_KEEP`, and no week shown beside a server.

## Steps

1. **Done, on a computer:** 4 receive buffers with a server's traffic beside messages to groups.
2. **On a bridge, when there is one:** end a manual change on tanoclo, with no Matter in the image. It decides the preset and the boost.
3. **The free heap** before a step of cryptography, and the new `HEAP_BORROW_KEEP`.
4. **No week shown,** and the preset by step 2, with host tests for a home with a server.
5. **Pairing** by the button and the status page.
6. **Hot water,** by step 2.
7. **tado's cloud,** last.

## The ESP32-S3

It should hold everything with no cuts, as it has several times the memory **[I]**. But its image is built only with no server, its radio only listens, and nothing has run on a real board **[D]**. The server's session would have to be moved there first. So the original bridge is the shorter way. If the ESP32-S3 port gets a working radio anyway, it is the better home for the long term **[I]**.

## Decisions

1. **Decided** (jeverley, 26 and 27 December 2026): five apps, and a heap by the worst case, 32 KB with a server and 24 KB without. The work waits until something has run on real hardware.
2. **Open:** if a manual change cannot be ended, is Matter still wanted, with no way back to the schedule? Hot water is on and off in any case, in this image.
3. **Open:** may the status page show the setup code to anyone on the home network while the window is open?
