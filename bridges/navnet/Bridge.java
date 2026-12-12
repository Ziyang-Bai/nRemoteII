// SPDX-License-Identifier: GPL-3.0-only
package nremote.navnet;

import com.ti.eps.navnet.ClientListener;
import com.ti.eps.navnet.ConnectionHandle;
import com.ti.eps.navnet.Context;
import com.ti.eps.navnet.IntegerBox;
import com.ti.eps.navnet.NavNet;
import com.ti.eps.navnet.NodeHandle;
import com.ti.eps.navnet.OpHandle;
import com.ti.eps.navnet.server.ByteArrayRmo;
import com.ti.eps.navnet.server.ConnectionHandleRmo;
import com.ti.eps.navnet.server.IntegerBoxI;
import com.ti.eps.navnet.server.IntegerBoxRmo;
import com.ti.eps.navnet.server.RemoteNavnetServerI;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.PrintStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.rmi.NoSuchObjectException;
import java.rmi.Remote;
import java.rmi.RemoteException;
import java.rmi.registry.LocateRegistry;
import java.rmi.server.RMISocketFactory;
import java.rmi.server.UnicastRemoteObject;
import java.util.Arrays;
import java.util.Base64;
import java.util.LinkedHashSet;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

public final class Bridge implements AutoCloseable {
    private static final int MAX_PACKET = 1440;
    private static final int MAX_LINE = 2048;
    private static PrintStream protocol;

    private RemoteNavnetServerI server;
    private Listener listener;
    private ConnectionHandleRmo connection;
    private ByteArrayRmo readBuffer;
    private IntegerBoxRmo readCount;
    private volatile NodeHandle node;
    private volatile boolean opened;
    private volatile boolean failed;
    private boolean registered;
    private final AtomicBoolean closing = new AtomicBoolean();
    private final AtomicBoolean reading = new AtomicBoolean();
    private final ExecutorService reader = Executors.newSingleThreadExecutor(r -> daemon("navnet-read", r));

    private static final class Failure extends Exception {
        final String code;
        Failure(String code, String message) {
            super(message);
            this.code = code;
        }
    }

    private static Thread daemon(String name, Runnable task) {
        Thread thread = new Thread(task, name);
        thread.setDaemon(true);
        return thread;
    }

    private static synchronized void reply(long id, String fields) {
        protocol.println("NNB1 " + id + " " + fields);
        protocol.flush();
    }

    private static void error(long id, String code, String message) {
        reply(id, "ERROR " + code + " " + Base64.getEncoder().encodeToString(message.getBytes(StandardCharsets.UTF_8)));
    }

    private static void status(String code, String call, int value) throws Failure {
        if (value != NavNet.TI_NN_SUCCESS)
            throw new Failure(code, call + " failed with TI status " + value + ".");
    }

    private final class Listener extends UnicastRemoteObject implements ClientListener {
        private final Set<NodeHandle> nodes = new LinkedHashSet<>();
        private volatile boolean ready = true;

        Listener() throws RemoteException {}

        public int ConnectionCallback() { return 1; }
        public boolean getStatus() { return ready; }
        public void setStatus(boolean value) { ready = value; }

        public synchronized void NodeNotifyCallback(NodeHandle value, int event) {
            if (value == null || value.getCPtr() == 0)
                return;
            if (event == 1)
                nodes.add(value);
            else if (event == 2)
                nodes.remove(value);
            notifyAll();
            if (opened && !closing.get() && !failed) {
                if (nodes.size() > 1) {
                    failed = true;
                    error(0, "MULTIPLE", "More than one calculator is active; only one is supported.");
                } else if (!nodes.contains(node)) {
                    failed = true;
                    error(0, "NODE", "The selected calculator disconnected.");
                }
            }
        }

        synchronized NodeHandle awaitNode(int timeoutMs) throws InterruptedException, Failure {
            long deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(timeoutMs);
            while (nodes.isEmpty()) {
                long left = deadline - System.nanoTime();
                if (left <= 0)
                    throw new Failure("NODE", "The existing TI server has no connected calculator.");
                TimeUnit.NANOSECONDS.timedWait(this, left);
            }
            // Current-node notifications may arrive on separate RMI callback threads.
            long settle = Math.min(deadline, System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(100));
            while (nodes.size() == 1) {
                long left = settle - System.nanoTime();
                if (left <= 0)
                    break;
                TimeUnit.NANOSECONDS.timedWait(this, left);
            }
            if (nodes.size() > 1)
                throw new Failure("MULTIPLE", "More than one calculator is active; only one is supported.");
            if (nodes.isEmpty())
                throw new Failure("NODE", "The calculator disconnected during discovery.");
            return nodes.iterator().next();
        }

        synchronized void confirmNode() throws Failure {
            if (nodes.size() > 1)
                throw new Failure("MULTIPLE", "More than one calculator is active; only one is supported.");
            if (!nodes.contains(node))
                throw new Failure("NODE", "The calculator disconnected while opening the channel.");
            opened = true;
        }

        public void serviceCallback(ConnectionHandle c, Context x) throws RemoteException {
            throw new RemoteException("service not registered by this client");
        }
        public void gmessageCallback(ConnectionHandle c, Context x) throws RemoteException {
            throw new RemoteException("message service not requested");
        }
        public void messageCallback(NodeHandle n, String s, int v) throws RemoteException {
            throw new RemoteException("message service not requested");
        }
        public int syncCallback(int a, String[] b, int c, OpHandle d, NodeHandle e) throws RemoteException {
            throw new RemoteException("sync service not requested");
        }
        public int loginCallback(NodeHandle n, String a, String b, IntegerBoxI c,
                                 IntegerBoxI d, IntegerBoxI e) throws RemoteException {
            throw new RemoteException("login service not requested");
        }
    }

    private void open(int service, int timeoutMs) throws Exception {
        try {
            server = (RemoteNavnetServerI) LocateRegistry.getRegistry("127.0.0.1", 1099)
                .lookup("RemoteNavnetServer");
        } catch (RemoteException | java.rmi.NotBoundException e) {
            throw new Failure("SERVER", "The existing TI NavNet server is unavailable; open TI Student Software first.");
        }
        listener = new Listener();
        registered = true; // Unregister even if the registration reply is lost.
        status("SERVER", "registerNotifyCallback", server.registerNotifyCallback(listener));
        node = listener.awaitNode(timeoutMs);
        connection = new ConnectionHandleRmo();
        status("CONNECT", "connect", server.connect(node, service, connection));
        if (connection.getConnectionHandle() == null || connection.getConnectionHandle().getCPtr() == 0)
            throw new Failure("CONNECT", "TI returned an empty channel handle.");
        int capacity = server.getConnMaxPktSize(connection.getConnectionHandle());
        if (capacity <= 0 || capacity > MAX_PACKET)
            throw new Failure("CONNECT", "Unsupported NavNet packet capacity: " + capacity);
        readBuffer = new ByteArrayRmo();
        readCount = new IntegerBoxRmo();
        synchronized (listener) {
            listener.confirmNode();
            // NI connect is lazy. Only the host's subsequent NRP HELLO proves application liveness.
            reply(0, "OPEN 1 1 " + capacity);
        }
    }

    private void read(long id, int timeoutMs) {
        String response;
        try {
            readBuffer.setArraySize(MAX_PACKET);
            readBuffer.createArray();
            readCount.setIntegerBox(new IntegerBox(MAX_PACKET));
            // No write or listener monitor is held across this potentially 62-second RMI call.
            int result = server.read(connection.getConnectionHandle(), timeoutMs, readBuffer, readCount);
            if (result == NavNet.TI_NN_ERR_INCOMPLETE_TRANSACTION) {
                response = "TIMEOUT";
            } else {
                status("READ", "read", result);
                int count = readCount.getIntegerBox().getValue();
                byte[] bytes = readBuffer.getByteArray();
                if (count < 0 || count > MAX_PACKET || bytes == null || count > bytes.length)
                    throw new Failure("READ", "TI returned an invalid packet length.");
                response = count == 0 ? "TIMEOUT" : "DATA " + count + " "
                    + Base64.getEncoder().encodeToString(count == bytes.length ? bytes : Arrays.copyOf(bytes, count));
            }
        } catch (Failure e) {
            failed = true;
            reading.set(false);
            if (!closing.get())
                error(id, e.code, e.getMessage());
            return;
        } catch (RemoteException e) {
            failed = true;
            reading.set(false);
            if (!closing.get())
                error(id, "READ", "The TI server could not complete the channel read.");
            return;
        }
        reading.set(false);
        if (!closing.get())
            reply(id, response);
    }

    private static String line() throws IOException, Failure {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream(128);
        for (;;) {
            int c = System.in.read();
            if (c == -1) {
                if (bytes.size() == 0)
                    return null;
                throw new Failure("PROTOCOL", "Truncated IPC command.");
            }
            if (c == '\n') {
                byte[] value = bytes.toByteArray();
                int size = value.length;
                if (size > 0 && value[size - 1] == '\r')
                    --size;
                return new String(value, 0, size, StandardCharsets.US_ASCII);
            }
            if ((c < 32 && c != '\r') || c > 126 || bytes.size() == MAX_LINE)
                throw new Failure("PROTOCOL", "Invalid or oversized IPC command.");
            bytes.write(c);
        }
    }

    private static long number(String text, long max) throws Failure {
        try {
            long value = Long.parseLong(text);
            if (value < 0 || value > max || !Long.toString(value).equals(text))
                throw new NumberFormatException();
            return value;
        } catch (NumberFormatException e) {
            throw new Failure("PROTOCOL", "Invalid IPC integer.");
        }
    }

    private void commands() throws Exception {
        for (String line; (line = line()) != null;) {
            long id = 0;
            try {
                String[] fields = line.split(" ", -1);
                if (fields.length < 3 || !fields[0].equals("NNB1"))
                    throw new Failure("PROTOCOL", "Invalid IPC command header.");
                id = number(fields[1], 0xffffffffL);
                if (id == 0)
                    throw new Failure("PROTOCOL", "Control ID zero is reserved for startup and node errors.");
                if (fields[2].equals("CLOSE") && fields.length == 3) {
                    close();
                    reply(id, "CLOSED");
                    return;
                }
                if (failed)
                    throw new Failure("CLOSED", "The NavNet channel has failed; close it before reopening.");
                switch (fields[2]) {
                    case "WRITE" -> {
                        if (fields.length != 5)
                            throw new Failure("PROTOCOL", "WRITE needs a length and base64 payload.");
                        int size = (int) number(fields[3], MAX_PACKET);
                        byte[] bytes;
                        try {
                            bytes = Base64.getDecoder().decode(fields[4]);
                        } catch (IllegalArgumentException e) {
                            throw new Failure("PROTOCOL", "Invalid WRITE base64 payload.");
                        }
                        if (size == 0 || size != bytes.length
                                || !Base64.getEncoder().encodeToString(bytes).equals(fields[4]))
                            throw new Failure("PROTOCOL", "WRITE payload length or base64 encoding is invalid.");
                        status("WRITE", "write", server.write(connection.getConnectionHandle(), bytes, size));
                        reply(id, "WROTE " + size);
                    }
                    case "READ" -> {
                        if (fields.length != 4)
                            throw new Failure("PROTOCOL", "READ needs a timeout.");
                        int timeout = (int) number(fields[3], Integer.MAX_VALUE);
                        if (timeout == 0 || !reading.compareAndSet(false, true))
                            throw new Failure("PROTOCOL", "READ needs a positive timeout and no outstanding read.");
                        long readId = id;
                        reader.execute(() -> read(readId, timeout));
                    }
                    default -> throw new Failure("PROTOCOL", "Unknown IPC command.");
                }
            } catch (Failure e) {
                error(id, e.code, e.getMessage());
                return;
            } catch (RemoteException e) {
                error(id, "SERVER", "The TI server could not complete the channel command.");
                return;
            }
        }
    }

    private static void unexport(Remote object) {
        if (object == null)
            return;
        try {
            UnicastRemoteObject.unexportObject(object, true);
        } catch (NoSuchObjectException ignored) {
            // A concurrent close may already have released it.
        }
    }

    private static void cleanupStatus(String call, int result) {
        if (result != NavNet.TI_NN_SUCCESS)
            System.err.println(call + " returned TI status " + result);
    }

    public void close() {
        if (!closing.compareAndSet(false, true))
            return;
        opened = false;
        reader.shutdownNow();
        if (listener != null)
            listener.ready = false;
        Thread disconnect = daemon("navnet-disconnect", () -> {
            try {
                if (server != null && connection != null) {
                    ConnectionHandle handle = connection.getConnectionHandle();
                    if (handle != null && handle.getCPtr() != 0)
                        cleanupStatus("disconnect", server.disconnect(handle));
                }
            } catch (RemoteException e) {
                System.err.println("TI channel disconnect failed.");
            }
        });
        Thread unregister = daemon("navnet-unregister", () -> {
            try {
                if (server != null && registered)
                    cleanupStatus("unregisterNotifyCallback", server.unregisterNotifyCallback(listener));
            } catch (RemoteException e) {
                System.err.println("TI callback unregister failed.");
            }
        });
        disconnect.start();
        unregister.start();
        long deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(750);
        try {
            for (Thread thread : new Thread[] {disconnect, unregister}) {
                long left = deadline - System.nanoTime();
                if (left > 0)
                    TimeUnit.NANOSECONDS.timedJoin(thread, left);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        } finally {
            unexport(listener);
            unexport(connection);
            unexport(readBuffer);
            unexport(readCount);
        }
    }

    public static void main(String[] args) {
        protocol = System.out;
        System.setOut(System.err); // TI diagnostics must never become IPC or expose device names on stdout.
        System.setProperty("java.rmi.server.hostname", "127.0.0.1");
        System.setProperty("sun.rmi.transport.connectionTimeout", "1000");
        System.setProperty("sun.rmi.transport.tcp.handshakeTimeout", "1000");
        System.setProperty("sun.rmi.transport.tcp.responseTimeout", "70000");
        int exit = 0;
        Bridge bridge = new Bridge();
        try {
            RMISocketFactory.setSocketFactory(new RMISocketFactory() {
                public Socket createSocket(String host, int port) throws IOException {
                    return new Socket(host, port);
                }

                public ServerSocket createServerSocket(int port) throws IOException {
                    return new ServerSocket(port, 0, InetAddress.getByName("127.0.0.1"));
                }
            });
            if (args.length != 2)
                throw new Failure("PROTOCOL", "Expected service and node-discovery timeout arguments.");
            int service = (int) number(args[0], 65535);
            int timeout = (int) number(args[1], 60000);
            if (service == 0 || timeout == 0)
                throw new Failure("PROTOCOL", "Service and timeout must be positive.");
            bridge.open(service, Math.min(timeout, 5000));
            bridge.commands();
        } catch (Failure e) {
            error(0, e.code, e.getMessage());
            exit = 1;
        } catch (Exception e) {
            error(0, "SERVER", "The installed TI NavNet runtime could not complete the bridge operation.");
            System.err.println("NavNet bridge failure: " + e.getClass().getSimpleName());
            exit = 1;
        } finally {
            bridge.close();
        }
        // RMI exports and a TI read may otherwise keep the helper JVM alive after channel cancellation.
        System.exit(exit);
    }
}
