package com.example.twids;

import android.app.Activity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.widget.Button;
import android.widget.ScrollView;
import android.widget.TextView;

public class MainActivity extends Activity {
    private TextView logView;
    private ScrollView scrollView;
    private final StringBuilder history = new StringBuilder();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);
        logView = (TextView) findViewById(R.id.logView);
        scrollView = (ScrollView) findViewById(R.id.scrollView);

        wire(R.id.btnStart, new Runnable() {
            @Override
            public void run() {
                doStart();
            }
        });
        wire(R.id.btnStop, new Runnable() {
            @Override
            public void run() {
                doStop();
            }
        });
        wire(R.id.btnStatus, new Runnable() {
            @Override
            public void run() {
                doRequest("STATUS", new String[]{"status"});
            }
        });
        wire(R.id.btnEvents, new Runnable() {
            @Override
            public void run() {
                doRequest("EVENTS", new String[]{"events", "100"});
            }
        });
        wire(R.id.btnConns, new Runnable() {
            @Override
            public void run() {
                doRequest("CONNECTIONS", new String[]{"conns"});
            }
        });
        wire(R.id.btnHooks, new Runnable() {
            @Override
            public void run() {
                doRequest("HOOKS", new String[]{"hooks"});
            }
        });
        wire(R.id.btnSelfTest, new Runnable() {
            @Override
            public void run() {
                doSelfTest();
            }
        });
        wire(R.id.btnInstallHooks, new Runnable() {
            @Override
            public void run() {
                doInstallHooks();
            }
        });

        append("TWIDS " + TwidsNative.version() + " / " +
                TwidsNative.engineName() +
                "\nPress Start daemon to begin.\n");
    }

    private void wire(int id, final Runnable action) {
        Button b = (Button) findViewById(id);
        b.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                action.run();
            }
        });
    }

    private void append(final String line) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                history.append(line);
                if (history.length() > 48000) {
                    history.delete(0, history.length() - 32000);
                }
                logView.setText(history.toString());
                scrollView.post(new Runnable() {
                    @Override
                    public void run() {
                        scrollView.fullScroll(View.FOCUS_DOWN);
                    }
                });
            }
        });
    }

    private void startKeepAlive() {
        Intent i = new Intent(this, TwidsService.class);
        if (Build.VERSION.SDK_INT >= 26) {
            startForegroundService(i);
        } else {
            startService(i);
        }
    }

    private void doStart() {
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    TwidsSetup.writeConfig(MainActivity.this);
                } catch (Exception e) {
                    append("\nconfig error: " + e + "\n");
                    return;
                }
                int rc = TwidsNative.startDaemon(
                        TwidsSetup.configFile(MainActivity.this).getAbsolutePath(),
                        TwidsSetup.socketFile(MainActivity.this).getAbsolutePath(),
                        TwidsSetup.logFile(MainActivity.this).getAbsolutePath());
                String sock = TwidsSetup.socketFile(MainActivity.this).getAbsolutePath();
                String ping = "ERROR: not started";
                for (int i = 0; i < 30; i++) {
                    ping = TwidsNative.request(sock, new String[]{"ping"});
                    if (!ping.startsWith("ERROR")) {
                        break;
                    }
                    try {
                        Thread.sleep(100);
                    } catch (InterruptedException ignored) {
                    }
                }
                append("\nstartDaemon rc=" + rc + " ping=" + ping.trim() + "\n");
                if (!ping.startsWith("ERROR")) {
                    startKeepAlive();
                    String st = TwidsNative.request(sock, new String[]{"status"});
                    append(st);
                }
            }
        }).start();
    }

    private void doStop() {
        new Thread(new Runnable() {
            @Override
            public void run() {
                stopService(new Intent(MainActivity.this, TwidsService.class));
                TwidsNative.stopDaemon();
                append("\nTWIDS daemon stopped.\n");
            }
        }).start();
    }

    private void doRequest(final String title, final String[] tokens) {
        new Thread(new Runnable() {
            @Override
            public void run() {
                String body = TwidsNative.request(
                        TwidsSetup.socketFile(MainActivity.this).getAbsolutePath(),
                        tokens);
                append("\n== " + title + " ==\n" + body);
            }
        }).start();
    }

    private void doSelfTest() {
        new Thread(new Runnable() {
            @Override
            public void run() {
                append("\n== GOT SELF TEST ==\n" + TwidsNative.selfTest() + "\n");
            }
        }).start();
    }

    private void doInstallHooks() {
        new Thread(new Runnable() {
            @Override
            public void run() {
                String hook = TwidsSetup.hookLibraryPath(MainActivity.this);
                String sock = TwidsSetup.socketFile(MainActivity.this).getAbsolutePath();
                int rc = TwidsNative.installSelfHooks(hook, sock);
                append("\n== INSTALL SELF HOOKS ==\n" + hook +
                        "\nresult=" + (rc == 0 ? "loaded" : "failed") + "\n");
            }
        }).start();
    }
}
