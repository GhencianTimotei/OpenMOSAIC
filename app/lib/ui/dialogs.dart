import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import '../protocol.dart';
import 'look.dart';

Future<bool> _ask(BuildContext context, String title, String text, String yes) async =>
    await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: Text(title, style: const TextStyle(fontSize: 22, fontWeight: FontWeight.w800)),
        content: ConstrainedBox(
          constraints: const BoxConstraints(maxWidth: 380),
          child: Text(text, style: const TextStyle(fontSize: 15, height: 1.45)),
        ),
        actions: [
          Btn(label: 'Cancel', onTap: () => Navigator.pop(context, false)),
          Btn(label: yes, active: true, onTap: () => Navigator.pop(context, true)),
        ],
      ),
    ) ??
    false;

Future<bool> askDiscard(BuildContext context, Pedal p, int to) => _ask(
  context,
  'Load ${p.presets[to]}?',
  p.current < 0
      ? 'The chain you have now isn\'t saved as a preset and would be lost.'
      : 'Your changes to ${p.presets[p.current]} aren\'t saved and would be lost.',
  'Load',
);

Future<bool> askErase(BuildContext context, Pedal p, int i) =>
    _ask(context, 'Delete ${p.presets[i]}?', 'Preset ${presetId(i)} is deleted on the pedal. This can\'t be undone.', 'Delete');

Future<bool> askEraseFile(BuildContext context, String name, String what, String without) =>
    _ask(context, 'Delete $name?', 'The $what is deleted on the pedal. Presets that use it play without $without then. This can\'t be undone.', 'Delete');

Future<String?> askFileName(BuildContext context, String what, String file) {
  final s = file.replaceAll(RegExp(r'[^ -~]'), '').trim();
  return _name(context, 'Load $what', (s.length > 15 ? s.substring(0, 15) : s).trim(), 15, 'Load');
}

Future<String?> askName(BuildContext context, Pedal p, int i) {
  final old = p.presets[i];
  return _name(context, 'Save as ${presetId(i)}', old.isNotEmpty ? old : 'Preset ${presetId(i)}', 16, 'Save', old.isEmpty ? null : 'This replaces "$old".');
}

Future<String?> _name(BuildContext context, String title, String text, int max, String yes, [String? note]) {
  final t = TextEditingController(text: text);
  t.selection = TextSelection(baseOffset: 0, extentOffset: t.text.length);
  return showDialog<String>(
    context: context,
    builder: (context) {
      void ok() {
        if (t.text.trim().isNotEmpty) Navigator.pop(context, t.text.trim());
      }

      return AlertDialog(
        title: Text(title, style: const TextStyle(fontSize: 22, fontWeight: FontWeight.w800)),
        content: SizedBox(
          width: 320,
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              TextField(
                controller: t,
                autofocus: true,
                maxLength: max,
                onSubmitted: (_) => ok(),
                inputFormatters: [FilteringTextInputFormatter.allow(RegExp(r'[ -~]'))],
                decoration: const InputDecoration(
                  labelText: 'Name',
                  filled: true,
                  fillColor: Look.ground,
                  border: OutlineInputBorder(borderSide: BorderSide.none, borderRadius: BorderRadius.all(Radius.circular(8))),
                ),
              ),
              if (note != null) Text(note, style: const TextStyle(fontSize: 14, color: Look.warm)),
            ],
          ),
        ),
        actions: [
          Btn(label: 'Cancel', onTap: () => Navigator.pop(context)),
          Btn(label: yes, active: true, onTap: ok),
        ],
      );
    },
  );
}

Future<ModuleSpec?> pickModule(BuildContext context, Pedal p, String title) => showDialog<ModuleSpec>(
  context: context,
  builder: (context) {
    final groups = <String, List<ModuleSpec>>{};
    for (final m in p.modules) {
      (groups[m.category] ??= []).add(m);
    }
    return Dialog(
      child: ConstrainedBox(
        constraints: const BoxConstraints(maxWidth: 640, maxHeight: 620),
        child: SingleChildScrollView(
          padding: const EdgeInsets.fromLTRB(26, 22, 26, 26),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(title, style: const TextStyle(fontSize: 24, fontWeight: FontWeight.w800)),
              for (final g in groups.entries) ...[
                Padding(
                  padding: const EdgeInsets.only(top: 16, bottom: 8),
                  child: Text(
                    g.key,
                    style: const TextStyle(fontSize: 14, fontWeight: FontWeight.w600, color: Look.soft),
                  ),
                ),
                Wrap(
                  spacing: 8,
                  runSpacing: 8,
                  children: [
                    for (final m in g.value)
                      Material(
                        color: Look.category(m.category),
                        borderRadius: BorderRadius.circular(9),
                        child: InkWell(
                          borderRadius: BorderRadius.circular(9),
                          hoverColor: Colors.white24,
                          onTap: () => Navigator.pop(context, m),
                          child: Padding(
                            padding: const EdgeInsets.symmetric(horizontal: 18, vertical: 12),
                            child: Text(
                              m.name,
                              style: const TextStyle(fontSize: 16, fontWeight: FontWeight.w700, color: Look.ink),
                            ),
                          ),
                        ),
                      ),
                  ],
                ),
              ],
            ],
          ),
        ),
      ),
    );
  },
);

void showSettings(BuildContext context, Pedal p) => showDialog<void>(
  context: context,
  builder: (context) => Dialog(
    child: ConstrainedBox(
      constraints: const BoxConstraints(maxWidth: 600),
      child: SingleChildScrollView(
        padding: const EdgeInsets.fromLTRB(26, 22, 26, 22),
        child: ListenableBuilder(
          listenable: p,
          builder: (context, _) {
            Widget row(String name, Widget w) => Padding(
              padding: const EdgeInsets.symmetric(vertical: 7),
              child: Wrap(
                alignment: WrapAlignment.spaceBetween,
                crossAxisAlignment: WrapCrossAlignment.center,
                runSpacing: 6,
                children: [
                  SizedBox(
                    width: 150,
                    child: Text(name, style: const TextStyle(fontSize: 15, fontWeight: FontWeight.w600)),
                  ),
                  w,
                ],
              ),
            );
            Widget choice(Sys s, List<String> l) => Choices(labels: l, value: p.sys(s), onChanged: (i) => p.setSys(s, i));
            Widget slide(Sys s, double min, double max, String text, [int k = 1]) => Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                SizedBox(
                  width: 240,
                  child: Slider(
                    value: (p.sys(s) / k).clamp(min, max),
                    min: min,
                    max: max,
                    activeColor: Look.ink,
                    inactiveColor: Look.line,
                    onChanged: (v) => p.setSys(s, v.round() * k),
                  ),
                ),
                SizedBox(
                  width: 70,
                  child: Text(
                    text,
                    textAlign: TextAlign.right,
                    style: const TextStyle(fontSize: 14, fontFeatures: Look.figures),
                  ),
                ),
              ],
            );
            final bt = const ['no Bluetooth chip', 'off', 'waiting for a phone', 'connected', 'playing'][p.sys(Sys.bluetoothState).clamp(0, 4)];
            return Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                const Text('Pedal settings', style: TextStyle(fontSize: 24, fontWeight: FontWeight.w800)),
                const SizedBox(height: 12),
                row('Input jack', choice(Sys.input, const ['Left', 'Right', 'Stereo', 'Sum', 'Off'])),
                row('Computer sound', choice(Sys.usb, const ['After effects', 'Through effects'])),
                row('Bluetooth, $bt', choice(Sys.bluetooth, const ['Off', 'After effects', 'Through effects'])),
                row('Bluetooth volume', slide(Sys.bluetoothVolume, 0, 100, '${p.sys(Sys.bluetoothVolume)}%')),
                row('Footswitches', choice(Sys.foot, const ['Modules', 'Presets'])),
                row('Tempo', slide(Sys.tempo, 30, 300, '${p.tempo.toStringAsFixed(p.sys(Sys.tempo) % 10 == 0 ? 0 : 1)} BPM', 10)),
                const SizedBox(height: 14),
                Align(
                  alignment: Alignment.centerRight,
                  child: Btn(label: 'Done', active: true, onTap: () => Navigator.pop(context)),
                ),
              ],
            );
          },
        ),
      ),
    ),
  ),
);
