import 'dart:io';

import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import 'demo.dart';
import 'pedal.dart';
import 'transport.dart';
import 'ui/home.dart';
import 'ui/look.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  runApp(const App());
}

class App extends StatefulWidget {
  const App({super.key, this.pedal});

  /// For tests; otherwise the one on USB.
  final Pedal? pedal;
  @override
  State<App> createState() => _AppState();
}

class _AppState extends State<App> {
  /// The real pedal stays connected during the demo.
  late final Pedal _pedal = widget.pedal ?? Pedal(DeviceTransport(), memory: Directory.systemTemp);
  Pedal? _demo;

  @override
  void initState() {
    super.initState();
    // flutter run --dart-define=DEMO=true: straight to the demo, and stay there
    if (_always) {
      _startDemo();
    } else {
      _pedal.addListener(_arrived);
    }
  }

  static const _always = bool.fromEnvironment('DEMO');

  @override
  void dispose() {
    _pedal.removeListener(_arrived);
    _demo?.dispose();
    if (widget.pedal == null) _pedal.dispose();
    super.dispose();
  }

  /// A real pedal ends the demo.
  void _arrived() {
    if (_demo != null && _pedal.link == Link.ready) _endDemo();
  }

  Future<void> _startDemo() async {
    final t = await rootBundle.loadString('assets/demo.txt');
    if (mounted && _demo == null) setState(() => _demo = Pedal(DemoTransport(t)));
  }

  void _endDemo() {
    final old = _demo!;
    setState(() => _demo = null);
    WidgetsBinding.instance.addPostFrameCallback((_) => old.dispose());
  }

  @override
  Widget build(BuildContext context) => MaterialApp(
    title: 'OpenMOSAIC',
    debugShowCheckedModeBanner: false,
    theme: Look.theme(),
    home: Home(_demo ?? _pedal, key: ObjectKey(_demo ?? _pedal), onDemo: _demo == null ? _startDemo : null, onLeaveDemo: _demo == null ? null : _endDemo),
  );
}
