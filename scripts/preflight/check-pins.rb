#!/usr/bin/env ruby
# Supply-chain pins in the workflow files (T-20; CLAUDE.md, "Supply chain").
#
#   check-pins.rb [--plan FILE] PATH...   every PATH is a workflow or composite-action YAML file or a
#                                         directory searched recursively for *.yml / *.yaml (a missing
#                                         PATH is skipped); prints "ok <file>: ..." or "fail <file>: ..."
#                                         per file; exit 1 if any failed (used by docs-check.sh)
#
# Rules, per file (YAML parsed with the same library docs-check.sh uses for the workflows):
#   * every `uses:` (step, composite-action step, or job-level reusable workflow) is local (./...),
#     or owner/repo[/path]@<exactly 40 lowercase hex digits>, or docker://IMAGE@sha256:<64 hex>.
#     A tag, a branch, a short or upper-case SHA, a docker reference without digest, or an expression
#     in `uses:` fails.
#   * every `runs-on:` label (scalar, list, or `labels:` of a mapping) is versioned: ubuntu-, windows-
#     or macos- followed by a version number, optionally with a suffix (ubuntu-24.04, ubuntu-22.04-arm,
#     windows-2025, windows-11-arm, macos-26). `*-latest`, bare family names (ubuntu) and
#     `self-hosted` alone fail. A label that is the expression `${{ matrix.KEY }}` is resolved to the
#     values of that matrix key in the same job (plain lists and `include:` entries). Any other
#     expression, or a matrix key with no values, fails closed.
#   * If the matrix (or its `include:`) is itself an expression (`fromJSON(needs.plan.outputs.matrix)`),
#     the values are taken from the `"KEY":"value"` pairs of the JSON rows in the file given with
#     --plan (scripts/ci/plan.sh builds them); without --plan, or when it holds no such pair, the
#     check fails closed.
#   * a job-level `container:` or `services:` image must carry an @sha256:<64 hex> digest.
# Limits: steps that start containers inside `run:` (docker run in a script) are not read here.
require "yaml"

SHA40 = /\A[0-9a-f]{40}\z/
DIGEST = /@sha256:[0-9a-f]{64}\z/
LABEL = /\A(ubuntu|windows|macos)-\d+(\.\d+)*(-[a-z0-9]+)*\z/

def parse_yaml(f)
  YAML.load_file(f, aliases: true)
rescue ArgumentError
  YAML.load_file(f)
end

def check_uses(v)
  return "uses: is not a string" unless v.is_a?(String)
  return "uses: '#{v}' contains an expression and cannot be pinned" if v.include?("${{")
  return nil if v.start_with?("./")
  if v.start_with?("docker://")
    return v =~ DIGEST ? nil : "uses: '#{v}' is a docker image without an @sha256: digest"
  end
  m = v.match(/\A[^\/@\s]+\/[^@\s]+@(.+)\z/)
  return "uses: '#{v}' has no @ref (pin it by full commit SHA)" unless m
  m[1] =~ SHA40 ? nil : "uses: '#{v}' is not pinned by a full 40-digit lowercase commit SHA"
end

def check_image(where, img)
  img = img["image"] if img.is_a?(Hash)
  return "#{where}: no image string" unless img.is_a?(String)
  img =~ DIGEST ? nil : "#{where}: image '#{img}' has no @sha256: digest"
end

# Values of matrix key KEY for one job: [values, errors].
def matrix_values(job, key, plan_text)
  vals = []
  errs = []
  mx = (job["strategy"].is_a?(Hash) ? job["strategy"]["matrix"] : nil)
  from_plan = lambda do
    found = plan_text ? plan_text.scan(/"#{Regexp.escape(key)}"\s*:\s*"([^"]*)"/).flatten : []
    if found.empty?
      errs << "matrix.#{key} comes from an expression and no \"#{key}\" values are available (--plan)"
    else
      vals.concat(found)
    end
  end
  if mx.is_a?(String)
    from_plan.call
  elsif mx.is_a?(Hash)
    own = mx[key]
    if own.is_a?(Array)
      vals.concat(own.map(&:to_s))
    elsif own.is_a?(String)
      from_plan.call
    elsif !own.nil?
      vals << own.to_s
    end
    inc = mx["include"]
    if inc.is_a?(Array)
      inc.each { |e| vals << e[key].to_s if e.is_a?(Hash) && e.key?(key) }
    elsif inc.is_a?(String)
      from_plan.call
    end
  end
  errs << "matrix.#{key} has no values in this job" if vals.empty? && errs.empty?
  [vals, errs]
end

def check_labels(name, job, plan_text)
  errs = []
  ro = job["runs-on"]
  ro = ro["labels"] if ro.is_a?(Hash)
  ro = [ro] unless ro.is_a?(Array)
  if job["runs-on"].is_a?(Hash) && job["runs-on"]["labels"].nil?
    errs << "job #{name}: runs-on has no labels (a runner group alone is not a pinned image)"
  end
  ro.each do |label|
    unless label.is_a?(String)
      errs << "job #{name}: runs-on label '#{label}' is not a string"
      next
    end
    if label =~ /\A\s*\$\{\{\s*matrix\.([A-Za-z0-9_-]+)\s*\}\}\s*\z/
      vals, e = matrix_values(job, Regexp.last_match(1), plan_text)
      errs.concat(e.map { |x| "job #{name}: #{x}" })
      vals.each { |v| errs << "job #{name}: runner label '#{v}' (from #{label.strip}) is not a versioned image" unless v =~ LABEL }
    elsif label.include?("${{")
      errs << "job #{name}: runs-on '#{label}' is an expression this check cannot resolve (only ${{ matrix.KEY }})"
    elsif label !~ LABEL
      errs << "job #{name}: runner label '#{label}' is not a versioned image (e.g. ubuntu-24.04; no -latest, no bare family)"
    end
  end
  errs
end

def walk(node, errs, path = "")
  case node
  when Hash
    node.each do |k, v|
      if k == "uses"
        e = check_uses(v)
        errs << "#{path.empty? ? '' : path + ': '}#{e}" if e
      else
        walk(v, errs, "#{path}/#{k}")
      end
    end
  when Array
    node.each_with_index { |v, i| walk(v, errs, "#{path}[#{i}]") }
  end
end

def check_file(f, plan_text)
  errs = []
  y = parse_yaml(f)
  raise "top level is not a mapping" unless y.is_a?(Hash)
  walk(y, errs)
  jobs = y["jobs"]
  (jobs.is_a?(Hash) ? jobs : {}).each do |name, job|
    next unless job.is_a?(Hash)
    errs.concat(check_labels(name, job, plan_text)) if job.key?("runs-on")
    if job.key?("container")
      e = check_image("job #{name} container", job["container"])
      errs << e if e
    end
    if job.key?("services")
      if job["services"].is_a?(Hash)
        job["services"].each do |sn, sv|
          e = check_image("job #{name} service #{sn}", sv)
          errs << e if e
        end
      else
        errs << "job #{name}: services is not a mapping"
      end
    end
  end
  errs
rescue StandardError, Psych::Exception => e
  ["cannot check: #{e.message.lines.first.to_s.strip}"]
end

plan = nil
paths = []
args = ARGV.dup
until args.empty?
  a = args.shift
  if a == "--plan"
    plan = args.shift
  else
    paths << a
  end
end
plan_text = plan && File.file?(plan) ? File.read(plan) : nil
files = paths.flat_map do |p|
  if File.directory?(p)
    Dir.glob(File.join(p, "**", "*.{yml,yaml}"))
  elsif File.file?(p)
    [p]
  else
    []
  end
end.sort
puts "ok (none): no workflow or action files in #{paths.join(' ')}" if files.empty?
bad = 0
files.each do |f|
  errs = check_file(f, plan_text)
  if errs.empty?
    puts "ok #{f}: every uses: pinned by commit, runner images versioned, container images by digest"
  else
    puts "fail #{f}: #{errs.join('; ')}"
    bad += 1
  end
end
exit(bad.zero? ? 0 : 1)
