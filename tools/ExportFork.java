// Exports a searchable inventory and local pseudocode from an analyzed fork executable.
//@category Analysis

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Data;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.Listing;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.Symbol;

import java.io.BufferedWriter;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

public class ExportFork extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] arguments = getScriptArgs();
        if (arguments.length == 0) {
            throw new IllegalArgumentException("Pass a new export directory followed by optional --normalize and function RVAs.");
        }
        Path output = Files.createDirectory(Path.of(arguments[0]));
        Path sources = Files.createDirectory(output.resolve("pseudocode"));
        String build = "Image\t" + currentProgram.getExecutablePath() + "\n"
            + "SHA-256\t" + currentProgram.getExecutableSHA256() + "\n"
            + "Image base\t" + currentProgram.getImageBase() + "\n"
            + "Language\t" + currentProgram.getLanguageID() + "\n"
            + "Compiler\t" + currentProgram.getCompilerSpec().getCompilerSpecID() + "\n";
        Files.writeString(output.resolve("image.tsv"), build);
        Listing listing = currentProgram.getListing();
        boolean normalize = arguments.length > 1 && arguments[1].equals("--normalize");
        int firstRva = normalize ? 2 : 1;
        boolean focused = arguments.length > firstRva;
        if (!focused) {
            exportInventory(output, listing);
        }
        Iterable<Function> functions = focused ? selectFunctions(arguments, firstRva)
            : currentProgram.getFunctionManager().getFunctions(true);

        DecompInterface decompiler = new DecompInterface();
        decompiler.toggleCCode(true);
        decompiler.toggleSyntaxTree(false);
        if (focused) {
            DecompileOptions options = new DecompileOptions();
            options.setMaxPayloadMBytes(64);
            decompiler.setOptions(options);
        }
        if (normalize) {
            decompiler.setSimplificationStyle("normalize");
        }
        try {
            if (!decompiler.openProgram(currentProgram)) {
                throw new IOException(decompiler.getLastMessage());
            }
            exportFunctions(output, sources, listing, decompiler, functions, focused ? 90 : 15);
        } finally {
            decompiler.dispose();
        }
    }

    private List<Function> selectFunctions(String[] arguments, int firstRva) {
        List<Function> functions = new ArrayList<>();
        for (int index = firstRva; index < arguments.length; index++) {
            Address entry = currentProgram.getImageBase().add(Long.decode(arguments[index]));
            Function function = currentProgram.getFunctionManager().getFunctionAt(entry);
            if (function == null) {
                throw new IllegalArgumentException("No analyzed function at RVA " + arguments[index]);
            }
            functions.add(function);
        }
        functions.sort((first, second) -> first.getEntryPoint().compareTo(second.getEntryPoint()));
        return functions;
    }

    private void exportInventory(Path output, Listing listing) throws Exception {
        try (BufferedWriter sections = Files.newBufferedWriter(output.resolve("sections.tsv"));
             BufferedWriter symbols = Files.newBufferedWriter(output.resolve("symbols.tsv"));
             BufferedWriter strings = Files.newBufferedWriter(output.resolve("strings.tsv"))) {
            sections.write("start_rva\tbytes\tpermissions\tname\n");
            for (MemoryBlock block : currentProgram.getMemory().getBlocks()) {
                String permissions = (block.isRead() ? "r" : "-") + (block.isWrite() ? "w" : "-")
                    + (block.isExecute() ? "x" : "-");
                row(sections, location(block.getStart()), Long.toString(block.getSize()), permissions, block.getName());
            }
            symbols.write("location\tkind\tname\n");
            for (Symbol symbol : currentProgram.getSymbolTable().getAllSymbols(true)) {
                monitor.checkCancelled();
                row(symbols, location(symbol.getAddress()), symbol.getSymbolType().toString(), symbol.getName(true));
            }
            strings.write("rva\tvalue\n");
            for (Data data : listing.getDefinedData(true)) {
                monitor.checkCancelled();
                if (data.getValue() instanceof String value) {
                    row(strings, location(data.getAddress()), value);
                }
            }
        }
    }

    private void exportFunctions(Path output, Path sources, Listing listing, DecompInterface decompiler,
            Iterable<Function> selectedFunctions, int timeout) throws Exception {
        int count = 0;
        int recovered = 0;
        int calls = 0;
        long shard = -1;
        BufferedWriter source = null;
        try (BufferedWriter functions = Files.newBufferedWriter(output.resolve("functions.tsv"));
             BufferedWriter edges = Files.newBufferedWriter(output.resolve("calls.tsv"))) {
            functions.write("rva\tlast_body_rva\tname\tcalling_convention\tstatus\toutput\tdetail\n");
            edges.write("caller_rva\tcall_rva\ttarget\n");
            for (Function function : selectedFunctions) {
                monitor.checkCancelled();
                Address entry = function.getEntryPoint();
                long rva = entry.subtract(currentProgram.getImageBase());
                long nextShard = rva & ~0x3ffffL;
                String filename = "rva-%08x.c".formatted(nextShard);
                if (shard != nextShard) {
                    if (source != null) {
                        source.close();
                    }
                    source = Files.newBufferedWriter(sources.resolve(filename));
                    shard = nextShard;
                }
                for (Instruction instruction : listing.getInstructions(function.getBody(), true)) {
                    if (!instruction.getFlowType().isCall()) {
                        continue;
                    }
                    Address[] targets = instruction.getFlows();
                    if (targets.length == 0) {
                        row(edges, location(entry), location(instruction.getAddress()), "unresolved");
                        calls++;
                    }
                    for (Address target : targets) {
                        row(edges, location(entry), location(instruction.getAddress()), location(target));
                        calls++;
                    }
                }

                DecompileResults result = decompiler.decompileFunction(function, timeout, monitor);
                boolean complete = result.decompileCompleted() && result.getDecompiledFunction() != null;
                String name = function.getName(true);
                String relativePath = complete ? "pseudocode/" + filename : "assembly/" + location(entry) + ".txt";
                row(functions, location(entry), location(function.getBody().getMaxAddress()), name,
                    function.getCallingConventionName(), complete ? "recovered" : "assembly",
                    relativePath, result.getErrorMessage());
                if (complete) {
                    source.write("\n/* RVA " + location(entry) + " " + name + " */\n");
                    source.write(result.getDecompiledFunction().getC());
                    recovered++;
                } else {
                    Path assembly = output.resolve(relativePath);
                    Files.createDirectories(assembly.getParent());
                    try (BufferedWriter listingText = Files.newBufferedWriter(assembly)) {
                        for (Instruction instruction : listing.getInstructions(function.getBody(), true)) {
                            row(listingText, location(instruction.getAddress()), instruction.toString());
                        }
                    }
                }
                count++;
                if (count % 500 == 0) {
                    functions.flush();
                    edges.flush();
                    source.flush();
                    println("Catalogued " + count + " functions, with " + recovered + " pseudocode results");
                }
            }
        } finally {
            if (source != null) {
                source.close();
            }
        }
        Files.writeString(output.resolve("summary.tsv"), "functions\t" + count + "\n"
            + "pseudocode_results\t" + recovered + "\n" + "call_rows\t" + calls + "\n");
        println("Finished exporting " + recovered + " of " + count + " functions to " + output);
    }

    private String location(Address address) {
        if (!address.isMemoryAddress() || !address.hasSameAddressSpace(currentProgram.getImageBase())) {
            return address.toString(true);
        }
        return "0x%08x".formatted(address.subtract(currentProgram.getImageBase()));
    }

    private static void row(BufferedWriter writer, String... values) throws IOException {
        for (int index = 0; index < values.length; index++) {
            if (index > 0) {
                writer.write('\t');
            }
            String value = values[index];
            if (value != null) {
                writer.write(value.replace("\t", "\\t").replace("\r", "\\r").replace("\n", "\\n"));
            }
        }
        writer.newLine();
    }
}
