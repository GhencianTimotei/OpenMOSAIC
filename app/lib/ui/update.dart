import 'dart:async';

import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../firmware.dart';
import '../pedal.dart';
import 'dialogs.dart';
import 'look.dart';

/// Choose a file, confirm, write it.
Future<void> updateFirmware(BuildContext context, Pedal p) async {
  if (p.transport.isWireless && !await Flasher.waiting()) {
    if (context.mounted) await tell(context, 'Plug in the cable', 'New firmware goes to the pedal over USB only. Connect the cable, then try again.');
    return;
  }
  final Firmware f;
  try {
    final file = await const MethodChannel('mosaic/files')
        .invokeMapMethod<String, Object?>('open', {'type': 'itb', 'message': 'Choose the firmware (OpenMOSAIC-firmware.itb)'});
    if (file == null) return;
    f = Firmware.parse(file['bytes']! as Uint8List);
  } on FormatException catch (e) {
    if (context.mounted) await tell(context, 'This file can\'t be used', e.message);
    return;
  } on PlatformException catch (e) {
    if (context.mounted) await tell(context, 'This file can\'t be used', e.message ?? 'It can\'t be read');
    return;
  } on MissingPluginException {
    if (context.mounted) await tell(context, 'Not possible here', 'Updating works in the Mac app only, so far.');
    return;
  }
  if (!context.mounted || !await askUpdate(context, f.day, known: p.link == Link.ready, original: p.link == Link.unsupported) || !context.mounted) return;
  await showDialog<void>(context: context, barrierDismissible: false, builder: (_) => _Update(Flasher(p.transport), f));
}

class _Update extends StatefulWidget {
  const _Update(this.flasher, this.firmware);
  final Flasher flasher;
  final Firmware firmware;
  @override
  State<_Update> createState() => _UpdateState();
}

class _UpdateState extends State<_Update> {
  FlashStep _step = FlashStep.waiting;
  double? _part;
  String? _failed;
  bool _done = false;
  bool get _busy => !_done && _failed == null;

  @override
  void initState() {
    super.initState();
    _run();
  }

  Future<void> _run() async {
    setState(() {
      _failed = null;
      _step = FlashStep.waiting;
      _part = null;
    });
    try {
      await widget.flasher.run(widget.firmware, (s, part) {
        if (mounted) {
          setState(() {
            _step = s;
            _part = part;
          });
        }
      });
      if (mounted) setState(() => _done = true);
    } on FormatException catch (e) {
      if (mounted) setState(() => _failed = e.message);
    }
  }

  @override
  Widget build(BuildContext context) => PopScope(
    canPop: !_busy,
    child: AlertDialog(
      title: Text(
        _done
            ? 'The pedal is up to date'
            : _failed != null
            ? 'The update did not finish'
            : 'Updating the pedal',
        style: const TextStyle(fontSize: 22, fontWeight: FontWeight.w800),
      ),
      content: SizedBox(
        width: 380,
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Semantics(
              liveRegion: true,
              child: Text(
                _failed ??
                    (_done
                        ? 'It started with the firmware of ${widget.firmware.day}.'
                        : switch (_step) {
                            FlashStep.waiting => 'Waiting for the pedal to go to update mode',
                            FlashStep.writing => 'Writing the firmware',
                            FlashStep.checking => 'Reading it back to compare',
                            FlashStep.starting => 'Starting the pedal',
                          }),
                style: const TextStyle(fontSize: 15, height: 1.45),
              ),
            ),
            if (_busy) ...[
              const SizedBox(height: 14),
              LinearProgressIndicator(value: _part, color: Look.warm, backgroundColor: Colors.black26, semanticsLabel: 'Updating'),
              const SizedBox(height: 14),
              const Text('Leave the cable in and the app open.', style: TextStyle(fontSize: 14, color: Look.soft)),
            ],
          ],
        ),
      ),
      actions: [
        if (_failed != null) Btn(label: 'Close', onTap: () => Navigator.pop(context)),
        if (_failed != null) Btn(label: 'Try again', active: true, onTap: _run),
        if (_done) Btn(label: 'Done', active: true, onTap: () => Navigator.pop(context)),
      ],
    ),
  );
}
