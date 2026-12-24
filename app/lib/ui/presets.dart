import 'package:material_ui/material_ui.dart';

import '../pedal.dart';
import '../protocol.dart';
import 'look.dart';

/// The pedal's 24 places: 8 banks of A, B, C.
class PresetList extends StatelessWidget {
  const PresetList(this.p, {super.key, required this.onLoad, required this.onSave, required this.onErase});
  final Pedal p;
  final ValueChanged<int> onLoad, onSave, onErase;
  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: p,
    builder: (context, _) => ListView.builder(
      padding: const EdgeInsets.fromLTRB(12, 0, 12, 16),
      itemCount: 8,
      itemBuilder: (context, bank) => Padding(
        padding: const EdgeInsets.only(bottom: 10),
        child: Column(children: [for (var i = bank * 3; i < bank * 3 + 3 && i < p.presets.length; i++) _Row(this, i)]),
      ),
    ),
  );
}

class _Row extends StatefulWidget {
  const _Row(this.list, this.i);
  final PresetList list;
  final int i;
  @override
  State<_Row> createState() => _RowState();
}

class _RowState extends State<_Row> {
  bool _hover = false;
  @override
  Widget build(BuildContext context) {
    final p = widget.list.p, i = widget.i, name = p.presets[i], here = i == p.current, empty = name.isEmpty;
    final fg = here
        ? Look.ground
        : empty
        ? Look.faint
        : Look.ink;
    return MouseRegion(
      onEnter: (_) => setState(() => _hover = true),
      onExit: (_) => setState(() => _hover = false),
      child: Material(
        color: here
            ? Look.warm
            : _hover
            ? Look.panel
            : Colors.transparent,
        borderRadius: BorderRadius.circular(8),
        child: InkWell(
          borderRadius: BorderRadius.circular(8),
          onTap: () => empty ? widget.list.onSave(i) : widget.list.onLoad(i),
          child: SizedBox(
            height: 36,
            child: Row(
              children: [
                const SizedBox(width: 10),
                SizedBox(
                  width: 32,
                  child: Text(
                    presetId(i),
                    style: TextStyle(fontSize: 15, fontWeight: FontWeight.w800, color: fg),
                  ),
                ),
                Expanded(
                  child: Text(
                    empty ? (_hover ? 'Save here' : 'Empty') : name,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(fontSize: 15, fontWeight: here ? FontWeight.w700 : FontWeight.w500, color: empty && _hover ? Look.ink : fg),
                  ),
                ),
                if (here && p.changed)
                  Tooltip(
                    message: 'Changed since it was saved',
                    child: Icon(Icons.circle, size: 8, color: fg),
                  ),
                if (!empty)
                  PopupMenuButton<int>(
                    tooltip: 'Save over it or delete it',
                    iconSize: 18,
                    padding: EdgeInsets.zero,
                    color: Look.raised,
                    icon: Icon(Icons.more_horiz_rounded, color: _hover || here ? fg : Colors.transparent),
                    onSelected: (k) => (k == 0 ? widget.list.onSave : widget.list.onErase)(i),
                    itemBuilder: (_) => const [PopupMenuItem(value: 0, child: Text('Save the chain here')), PopupMenuItem(value: 1, child: Text('Delete'))],
                  )
                else
                  const SizedBox(width: 10),
              ],
            ),
          ),
        ),
      ),
    );
  }
}
