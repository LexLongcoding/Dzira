# Dzira 1.0.1

- **Fixed: a pattern now stops when its trigger key's note ends.** Before, releasing a slot's trigger key
  (or the DAW's note ending) handed playback back to the selected pattern whenever SOURCE was Internal or Both,
  so the sequence carried on with the DAW; with PLAY on it carried on too. Now a trigger key takes over: from
  the first key until the DAW stops, patterns play only while a key is held, and the note-off stops the pattern
  right there, including swung, rolled or shifted hits still to come. A key also switches PLAY off. With no
  trigger keys used, SOURCE Internal / Both play the selected pattern with the DAW as before.
