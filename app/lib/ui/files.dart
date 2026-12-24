import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import '../wav.dart';
import '../nam.dart';
import 'dialogs.dart';
import 'look.dart';

/// What a module plays from: impulse responses or captures.
enum FileKind {
  ir('Cabinets', 'impulse response', 'a cabinet', 'wav', 'Choose an impulse response (WAV)'),
  nam('Captures', 'capture', 'it', 'nam', 'Choose a Neural Amp Modeler capture (.nam, A2)');

  const FileKind(this.title, this.what, this.without, this.type, this.prompt);
  final String title, what, without, type, prompt;

  static FileKind? of(String module) => switch (module) {
    'om.ir' => ir,
    'om.nam' => nam,
    _ => null,
  };
  List<String> names(Pedal p) => this == ir ? p.irs : p.nams;

  /// Those before it are built in.
  int firstOwn(Pedal p) => this == ir ? p.irsBuiltIn : 0;
  Future<String?> send(Pedal p, int place, String name, Uint8List file) async =>
      this == ir ? await p.sendIr(place, name, impulseFromWav(file)) : await p.sendNam(place, name, weightsFromNam(file));
  void check(Uint8List file) => this == ir ? impulseFromWav(file) : weightsFromNam(file);
  Future<String?> erase(Pedal p, int place) => this == ir ? p.eraseIr(place) : p.eraseNam(place);
}

/// The files on the pedal: choose, load one, delete.
class FileList extends StatelessWidget {
  const FileList(this.pedal, this.node, this.kind, {super.key});
  final Pedal pedal;
  final Node node;
  final FileKind kind;
  static const _files = MethodChannel('mosaic/files');

  Future<void> _load(BuildContext context) async {
    void say(String t) => pedal.problems.add(t);
    final names = kind.names(pedal), own = kind.firstOwn(pedal), place = names.indexOf('', own);
    if (place < 0) return say('All ${names.length - own} places are taken. Delete one first.');
    try {
      final f = await _files.invokeMapMethod<String, Object?>('open', {'type': kind.type, 'message': kind.prompt});
      if (f == null || !context.mounted) return;
      final bytes = f['bytes']! as Uint8List;
      kind.check(bytes);
      final name = await askFileName(context, kind.what, f['name']! as String);
      if (name == null) return;
      final e = await kind.send(pedal, place - own, name, bytes);
      if (e != null) return say(e);
      if (pedal.nodes.contains(node)) pedal.set(node, node.params.first, place + 1.0);
    } on FormatException catch (e) {
      say(e.message);
    } on PlatformException catch (e) {
      say(e.message ?? 'This file can\'t be read');
    } on MissingPluginException {
      say('Loading files works in the Mac app only, so far');
    }
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: Listenable.merge([pedal, node.params.first]),
    builder: (context, _) {
      final names = kind.names(pedal);
      if (names.isEmpty) return const SizedBox();
      final at = node.params.first.value.round() - 1, busy = pedal.progress;
      return Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Text(kind.title, style: const TextStyle(fontSize: 13, color: Look.soft)),
          const SizedBox(height: 6),
          for (final (i, name) in names.indexed)
            if (name.isNotEmpty) _row(context, i, name, i == at),
          if (names.every((n) => n.isEmpty)) const Text('None on the pedal yet', style: TextStyle(fontSize: 14, color: Look.ink)),
          const SizedBox(height: 10),
          if (busy == null)
            Btn(onPanel: true, icon: Icons.add_rounded, label: 'Load ${kind.type.toUpperCase()}', onTap: () => _load(context))
          else
            Semantics(
              label: 'Sending to the pedal',
              child: SizedBox(
                height: 36,
                child: Center(
                  child: LinearProgressIndicator(value: busy, color: Look.warm, backgroundColor: Colors.black26),
                ),
              ),
            ),
        ],
      );
    },
  );

  Widget _row(BuildContext context, int i, String name, bool chosen) => Semantics(
    selected: chosen,
    button: true,
    child: Material(
      color: chosen ? Look.ink : Colors.transparent,
      borderRadius: BorderRadius.circular(6),
      child: InkWell(
        borderRadius: BorderRadius.circular(6),
        onTap: () => pedal.set(node, node.params.first, i + 1.0),
        child: Padding(
          padding: const EdgeInsets.only(left: 10),
          child: SizedBox(
            height: 32,
            child: Row(
              children: [
                Expanded(
                  child: Text(
                    name,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(fontSize: 14, fontWeight: FontWeight.w600, color: chosen ? Look.ground : Look.ink),
                  ),
                ),
                if (i >= kind.firstOwn(pedal))
                  Tooltip(
                    message: 'Delete from the pedal',
                    child: InkWell(
                      customBorder: const CircleBorder(),
                      onTap: () async {
                        if (!await askEraseFile(context, name, kind.what, kind.without)) return;
                        final e = await kind.erase(pedal, i - kind.firstOwn(pedal));
                        if (e != null) pedal.problems.add(e);
                      },
                      child: Padding(
                        padding: const EdgeInsets.all(7),
                        child: Icon(Icons.delete_outline_rounded, size: 18, color: chosen ? Look.ground : Look.soft),
                      ),
                    ),
                  ),
              ],
            ),
          ),
        ),
      ),
    ),
  );
}
