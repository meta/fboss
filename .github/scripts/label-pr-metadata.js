'use strict';

const fs = require('fs');

const PROJECTS_PATH = '.github/pr-projects.json';
const PROJECT_LABEL_PREFIX = 'project:';
const PROJECT_LABEL_COLOR = '1d76db';
const UNKNOWN_VENDOR_LABEL = 'unknown-vendor';
const UNKNOWN_PROJECT_LABEL = 'unknown-project';
const UNKNOWN_LABEL_COLOR = 'd93f0b';
const WARNING_COMMENT_MARKER = '<!-- fboss-pr-metadata-warning -->';

async function removeLabel(github, params) {
  try {
    await github.rest.issues.removeLabel(params);
  } catch (error) {
    if (error.status !== 404) {
      throw error;
    }
  }
}

async function createLabel(github, params) {
  try {
    await github.rest.issues.createLabel(params);
  } catch (error) {
    if (error.status !== 422) {
      throw error;
    }
  }
}

module.exports = async function labelPullRequestMetadata({
  github,
  context,
  core,
}) {
  const {owner, repo} = context.repo;
  const issueNumber = context.payload.pull_request.number;
  const {data: pullRequest} = await github.rest.pulls.get({
    owner,
    repo,
    pull_number: issueNumber,
  });
  const {companies: validCompanies, npiProjects, nonNpiProjects} = JSON.parse(
    fs.readFileSync(PROJECTS_PATH, 'utf8'),
  );
  const configUrl =
    `https://github.com/${owner}/${repo}/blob/main/${PROJECTS_PATH}`;
  const projects = [...npiProjects, ...nonNpiProjects];
  const validProjects = new Set(projects.map(project => project.toLowerCase()));
  const currentLabels = await github.paginate(
    github.rest.issues.listLabelsOnIssue,
    {owner, repo, issue_number: issueNumber, per_page: 100},
  );
  const isManagedLabel = name => {
    const normalizedName = name.toLowerCase();
    return (
      validCompanies.includes(normalizedName) ||
      normalizedName.startsWith(PROJECT_LABEL_PREFIX) ||
      normalizedName === UNKNOWN_VENDOR_LABEL ||
      normalizedName === UNKNOWN_PROJECT_LABEL
    );
  };

  async function reconcileManagedLabels(desiredLabels) {
    const labelsToCreate = [...desiredLabels].filter(
      name => !validCompanies.includes(name),
    );
    if (labelsToCreate.length > 0) {
      const repositoryLabels = await github.paginate(
        github.rest.issues.listLabelsForRepo,
        {owner, repo, per_page: 100},
      );
      for (const name of labelsToCreate) {
        if (repositoryLabels.some(label => label.name.toLowerCase() === name)) {
          continue;
        }
        const isProject = name.startsWith(PROJECT_LABEL_PREFIX);
        await createLabel(github, {
          owner,
          repo,
          name,
          color: isProject ? PROJECT_LABEL_COLOR : UNKNOWN_LABEL_COLOR,
          description: isProject
            ? `FBOSS project: ${name.slice(PROJECT_LABEL_PREFIX.length)}`
            : name === UNKNOWN_VENDOR_LABEL
              ? 'Unrecognized vendor in the PR title'
              : 'Unrecognized project in the PR title',
        });
      }
    }
    const managedLabels = currentLabels.filter(({name}) =>
      isManagedLabel(name),
    );
    for (const {name} of managedLabels) {
      if (!desiredLabels.has(name.toLowerCase())) {
        await removeLabel(github, {
          owner,
          repo,
          issue_number: issueNumber,
          name,
        });
      }
    }
    if (desiredLabels.size > 0) {
      await github.rest.issues.addLabels({
        owner,
        repo,
        issue_number: issueNumber,
        labels: [...desiredLabels],
      });
    }
  }

  async function reconcileWarningComment(problem) {
    const comments = await github.paginate(github.rest.issues.listComments, {
      owner,
      repo,
      issue_number: issueNumber,
      per_page: 100,
    });
    const comment = comments.find(
      ({body, user}) =>
        user?.login === 'github-actions[bot]' &&
        body?.startsWith(WARNING_COMMENT_MARKER),
    );
    if (problem == null) {
      if (comment) {
        await github.rest.issues.deleteComment({
          owner,
          repo,
          comment_id: comment.id,
        });
      }
      return;
    }

    const body = [
      WARNING_COMMENT_MARKER,
      `@${pullRequest.user.login}, ${problem}`,
      'Please edit the title of your PR so the project label can be added.',
      'Expected format: `[CompanyName][ProjectName] Your PR title`.',
      'Example: `[Accton][minipack3n] Add transceiver support`.',
      `See [supported companies and projects](${configUrl}).`,
    ].join('\n\n');
    if (comment) {
      if (comment.body !== body) {
        await github.rest.issues.updateComment({
          owner,
          repo,
          comment_id: comment.id,
          body,
        });
      }
    } else {
      await github.rest.issues.createComment({
        owner,
        repo,
        issue_number: issueNumber,
        body,
      });
    }
  }

  const match = pullRequest.title.match(/^\[([^\]]+)\]\s*\[([^\]]+)\]\s+.+/);
  if (!match) {
    await reconcileManagedLabels(new Set());
    core.warning(
      'PR title must use the format "[CompanyName][ProjectName] Your PR title", ' +
        'for example "[Accton][minipack3n] Add transceiver support".',
    );
    await reconcileWarningComment(
      'the company/project prefix in your PR title is missing or incorrectly formatted.',
    );
    return;
  }

  const company = match[1].trim().toLowerCase();
  const project = match[2].trim().toLowerCase();
  const knownCompany = validCompanies.includes(company);
  const knownProject = validProjects.has(project);
  if (!knownCompany || !knownProject) {
    const desiredLabels = new Set(knownCompany ? [company] : []);
    const problems = [];
    if (!knownCompany) {
      desiredLabels.add(UNKNOWN_VENDOR_LABEL);
      problems.push('company');
      core.warning(`Company name "${match[1].trim()}" is not recognized.`);
    }
    if (!knownProject) {
      desiredLabels.add(UNKNOWN_PROJECT_LABEL);
      problems.push('project');
      core.warning(
        `Project name "${match[2].trim()}" is not recognized. ` +
          `See supported companies and projects: ${configUrl}.`,
      );
    }
    await reconcileManagedLabels(desiredLabels);
    await reconcileWarningComment(
      `the ${problems.join(' and ')} ${problems.length === 1 ? 'name' : 'names'} ` +
        `in your PR title ${problems.length === 1 ? 'is' : 'are'} not recognized.`,
    );
    return;
  }

  const projectLabel = `${PROJECT_LABEL_PREFIX}${project}`;
  await reconcileManagedLabels(new Set([company, projectLabel]));
  core.info(`Added labels "${company}" and "${projectLabel}".`);
  await reconcileWarningComment(null);
};
